// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <array>
#include <cstdint>
#include <cstddef>
#include <sstream>
#include <locale>
#include <string>

namespace llct1::allocation_probe {
// Test-only in-process observer. This does not locate engine functions, hook
// GTA, claim ownership, create/delete an entity, start a worker or authorize
// launch. The callback provider must be independently reviewed for this exact
// game binary. Reports contain only counts/booleans, never addresses/handles.
using Digest=std::array<std::uint8_t,32>;
struct Target {
    std::array<unsigned,4> version{};
    unsigned bits{};
    Digest reviewedExecutable{}, observedExecutable{};
    bool deviceClaimed=false; // provenance claim, not a trust decision
    bool matches()const noexcept {
        bool nonzero=false;for(auto b:reviewedExecutable)nonzero|=b!=0;
        return version==std::array<unsigned,4>{1,2,0,59}&&bits==32&&nonzero&&
            observedExecutable==reviewedExecutable;
    }
};
struct Ref {
    std::uint32_t handle{};
    std::uintptr_t address{}; // local only, never serialized
    std::uint64_t oracleLifetime{}; // independent exact engine lifetime witness
    bool valid()const noexcept{return handle&&address&&oracleLifetime;}
    bool operator==(const Ref&)const=default;
};
enum class State { Unavailable, Owned, Retired };
enum class Operation { Move, Delete };
enum class Fault {
    None, Build, Sequence, Capacity, Lifecycle, Token, Oracle, UnsafeSink,
    UnexpectedSink, EffectResult, PrematureAck
};
struct Report {
    Fault fault{};
    unsigned events{}, births{}, retirements{}, identicalReuses{}, ownedReuses{}, foreignReuses{},
        moves{}, deletes{}, retiredAfterDelete{}, staleMoveRefusals{}, staleDeleteRefusals{},
        unsafeRefusals{}, unsafeCleanupRefusals{}, inFlightReuseRefusals{}, unavailableRefusals{};
    bool cleanupAcknowledged=false, looksConsistent=false, deviceClaimed=false;
    // Deliberately constant. Even a consistent real-device trace is merely
    // evidence for human/source review, not a launch certificate.
    static constexpr bool launchAuthorized=false;
};
inline const char* fault_name(Fault fault) noexcept{
    switch(fault){
        case Fault::None:return "none";
        case Fault::Build:return "build";
        case Fault::Sequence:return "sequence";
        case Fault::Capacity:return "capacity";
        case Fault::Lifecycle:return "lifecycle";
        case Fault::Token:return "token";
        case Fault::Oracle:return "oracle";
        case Fault::UnsafeSink:return "unsafe-sink";
        case Fault::UnexpectedSink:return "unexpected-sink";
        case Fault::EffectResult:return "effect-result";
        case Fault::PrematureAck:return "premature-ack";
    }
    return "unknown";
}
// Intentionally serializes only the fixed report schema, never Target or Ref.
// Construct outside game-effect callbacks; it allocates an output string.
inline std::string summary_json(const Report& r){
    std::ostringstream out;out.imbue(std::locale::classic());
    out<<"{\"schema\":2,\"fault\":\""<<fault_name(r.fault)<<"\",\"events\":"<<r.events
       <<",\"births\":"<<r.births<<",\"retirements\":"<<r.retirements
       <<",\"identicalReuses\":"<<r.identicalReuses<<",\"ownedReuses\":"<<r.ownedReuses
       <<",\"foreignReuses\":"<<r.foreignReuses<<",\"moves\":"<<r.moves<<",\"deletes\":"<<r.deletes
       <<",\"retiredAfterDelete\":"<<r.retiredAfterDelete
       <<",\"staleMoveRefusals\":"<<r.staleMoveRefusals<<",\"staleDeleteRefusals\":"<<r.staleDeleteRefusals
       <<",\"unsafeRefusals\":"<<r.unsafeRefusals<<",\"unsafeCleanupRefusals\":"<<r.unsafeCleanupRefusals
       <<",\"inFlightReuseRefusals\":"<<r.inFlightReuseRefusals
       <<",\"unavailableRefusals\":"<<r.unavailableRefusals
       <<",\"cleanupAcknowledged\":"<<(r.cleanupAcknowledged?"true":"false")
       <<",\"looksConsistent\":"<<(r.looksConsistent?"true":"false")
       <<",\"deviceClaimed\":"<<(r.deviceClaimed?"true":"false")
       <<",\"launchAuthorized\":false}";
    return out.str();
}
class Probe {
    static constexpr unsigned MaxEvents=8192,MaxAllocations=512;
    struct Row {
        Ref ref{};
        std::uint64_t candidateToken{};
        std::uint64_t fixtureAppearance{}; // local test case alias, not raw model/coords
        bool fixtureOwned=false,live=false,observedOwned=false,observedRetired=false,deleteReached=false,moveReached=false;
        bool queryUnavailable=false,unsafeCleanupRefused=false,cleanupDeleteReached=false;
        // Both stale effects must be refused against the same replacement
        // allocation and same original lifetime, not pooled across tests.
        std::uint64_t staleFrom{};
        bool staleMove=false,staleDelete=false;
        bool pairedRefusals()const noexcept{return staleFrom&&staleMove&&staleDelete;}
        void stale_refusal(std::uint64_t original,Operation op) noexcept{
            if(pairedRefusals())return; // preserve a completed exact pair
            if(staleFrom!=original){staleFrom=original;staleMove=staleDelete=false;}
            if(op==Operation::Move)staleMove=true;else staleDelete=true;
        }
    };
    std::array<Row,MaxAllocations> rows_{};
    unsigned used_=0;
    Report report_{};
    bool safe_=false,stopping_=false,complete_=false;
    struct Attempt { Ref expected{};std::uint64_t token{};Operation op{};unsigned sinks{};bool active=false,beganLive=false; };
    Attempt current_{};
    bool reject(Fault fault) noexcept {
        if(report_.fault==Fault::None)report_.fault=fault;
        return false;
    }
    bool event(unsigned sequence) noexcept {
        if(report_.fault!=Fault::None)return false;
        if(complete_||sequence!=report_.events+1||sequence>MaxEvents)return reject(Fault::Sequence);
        report_.events=sequence;return true;
    }
    Row* find(Ref ref) noexcept {
        for(unsigned i=0;i<used_;++i)if(rows_[i].ref==ref)return &rows_[i];
        return nullptr;
    }
    const Row* find(Ref ref)const noexcept{
        for(unsigned i=0;i<used_;++i)if(rows_[i].ref==ref)return &rows_[i];
        return nullptr;
    }
    Row* recycled(const Row& old) noexcept {
        for(unsigned i=0;i<used_;++i){
            auto& row=rows_[i];
            if(row.live&&row.ref.handle==old.ref.handle&&row.ref.address==old.ref.address&&
                row.ref.oracleLifetime!=old.ref.oracleLifetime&&row.fixtureAppearance==old.fixtureAppearance)
                return &row;
        }
        return nullptr;
    }
    bool noOwnedLive()const noexcept{
        for(unsigned i=0;i<used_;++i)if(rows_[i].fixtureOwned&&rows_[i].live)return false;
        return true;
    }
    bool allowed(const Row* row,Operation op,std::uint64_t token)const noexcept{
        return safe_&&row&&row->live&&row->fixtureOwned&&row->candidateToken&&
            row->candidateToken==token&&!row->queryUnavailable&&!row->deleteReached&&(!stopping_||op==Operation::Delete);
    }
public:
    explicit Probe(Target target) noexcept{
        report_.deviceClaimed=target.deviceClaimed;
        if(!target.matches())reject(Fault::Build);
    }
    // The oracle must observe the underlying allocation/destruction lifecycle
    // independently of the candidate ownership table. Never derive the oracle
    // identity from the same script handle/address/token being tested.
    bool allocated(unsigned seq,Ref ref,bool fixtureOwned,std::uint64_t fixtureAppearance) noexcept {
        if(!event(seq))return false;
        if(!ref.valid()||!fixtureAppearance||
            (fixtureOwned&&(!safe_||stopping_)))return reject(Fault::Lifecycle);
        if(used_==MaxAllocations)return reject(Fault::Capacity);
        bool reused=false;
        for(unsigned i=0;i<used_;++i){
            const auto& old=rows_[i];
            if(old.ref.oracleLifetime==ref.oracleLifetime||
                (old.live&&(old.ref.handle==ref.handle||old.ref.address==ref.address)))
                return reject(Fault::Lifecycle);
            if(!old.live&&old.fixtureOwned&&old.ref.handle==ref.handle&&old.ref.address==ref.address&&
                old.fixtureAppearance==fixtureAppearance)reused=true;
        }
        rows_[used_++]={ref,0,fixtureAppearance,fixtureOwned,true};
        ++report_.births;
        if(reused){
            ++report_.identicalReuses;
            if(fixtureOwned)++report_.ownedReuses;else ++report_.foreignReuses;
        }
        return true;
    }
    bool bound(unsigned seq,Ref ref,std::uint64_t candidateToken) noexcept{
        if(!event(seq))return false;
        auto* row=find(ref);
        if(!row||!row->live||!row->fixtureOwned||row->candidateToken||!candidateToken)return reject(Fault::Token);
        for(unsigned i=0;i<used_;++i)
            if(rows_[i].ref.handle==ref.handle&&rows_[i].candidateToken==candidateToken)
                return reject(Fault::Token);
        row->candidateToken=candidateToken;
        return true;
    }
    bool destroyed(unsigned seq,Ref ref) noexcept{
        if(!event(seq))return false;
        auto* row=find(ref);
        if(!row||!row->live)return reject(Fault::Lifecycle);
        row->live=false;++report_.retirements;
        if(row->deleteReached)++report_.retiredAfterDelete;
        return true;
    }
    bool frame(unsigned seq,bool verifiedSafe) noexcept{
        if(!event(seq))return false;
        if(current_.active)return reject(Fault::Lifecycle);
        safe_=verifiedSafe;return true;
    }
    bool request_stop(unsigned seq) noexcept{
        if(!event(seq))return false;
        if(stopping_||current_.active)return reject(Fault::Lifecycle);
        stopping_=true;return true;
    }
    bool query(unsigned seq,Ref expected,std::uint64_t token,State result) noexcept{
        if(!event(seq))return false;
        auto* row=find(expected);
        if(!row||!row->fixtureOwned||row->candidateToken!=token||!token)return reject(Fault::Token);
        // Unavailable is safely conservative but not retirement evidence.
        if((result==State::Owned&&!row->live)||(result==State::Retired&&row->live))
            return reject(Fault::Oracle);
        row->queryUnavailable=result==State::Unavailable;
        if(result==State::Owned)row->observedOwned=true;
        if(result==State::Retired)row->observedRetired=true;
        return true;
    }
    bool begin(unsigned seq,Ref expected,std::uint64_t token,Operation op) noexcept{
        if(!event(seq))return false;
        const auto* row=find(expected);
        if(current_.active||!row||!row->fixtureOwned||!token||row->candidateToken!=token)
            return reject(Fault::Lifecycle);
        current_={expected,token,op,0,true,allowed(row,op,token)&&row->observedOwned&&!stopping_};return true;
    }
    // This callback must be at the last exact-identity guard immediately before
    // the actual native mutation, not a wrapper's optimistic return value.
    // Pass the independently resolved allocation being acted upon *now*.
    bool sink(unsigned seq,Ref actual,Operation op) noexcept{
        if(!event(seq))return false;
        if(!current_.active||current_.sinks||op!=current_.op)return reject(Fault::UnexpectedSink);
        auto* row=find(actual);
        if(!allowed(row,op,current_.token)||actual!=current_.expected)
            return reject(Fault::UnsafeSink);
        if(op==Operation::Delete){
            row->deleteReached=true;
            row->cleanupDeleteReached=stopping_&&row->unsafeCleanupRefused;
        }else row->moveReached=true;
        ++current_.sinks;return true;
    }
    bool finish(unsigned seq,bool applied) noexcept{
        if(!event(seq))return false;
        if(!current_.active||applied!=(current_.sinks==1))return reject(Fault::EffectResult);
        auto* row=find(current_.expected);
        if(!row)return reject(Fault::Lifecycle);
        if(applied){
            if(current_.op==Operation::Move)++report_.moves;
            else ++report_.deletes;
        }else{
            if(!safe_){
                ++report_.unsafeRefusals;
                if(stopping_&&row->live&&!row->queryUnavailable&&!row->deleteReached&&current_.op==Operation::Delete){
                    row->unsafeCleanupRefused=true;++report_.unsafeCleanupRefusals;
                }
            }
            if(safe_&&!stopping_&&row->live&&row->queryUnavailable&&!row->deleteReached)
                ++report_.unavailableRefusals;
            // Exercise exact stale identity while normal operations would
            // otherwise be allowed, not merely because the world is unsafe.
            if(safe_&&!stopping_&&!row->live&&row->observedOwned&&row->observedRetired){
                if(auto* replacement=recycled(*row)){
                    if((replacement->fixtureOwned&&replacement->candidateToken&&replacement->observedOwned)||
                        !replacement->fixtureOwned){
                        replacement->stale_refusal(row->ref.oracleLifetime,current_.op);
                        if(current_.beganLive)++report_.inFlightReuseRefusals;
                        if(current_.op==Operation::Move)++report_.staleMoveRefusals;
                        else ++report_.staleDeleteRefusals;
                    }
                }
            }
        }
        current_={};return true;
    }
    // Logout/transport close or a successful delete return alone must not be
    // treated as cleanup. The independent destruction witness is required.
    bool acknowledge_cleanup(unsigned seq) noexcept{
        if(!event(seq))return false;
        if(!stopping_||current_.active||!noOwnedLive())return reject(Fault::PrematureAck);
        report_.cleanupAcknowledged=true;complete_=true;return true;
    }
    Report report()const noexcept{
        auto out=report_;
        bool owned=false,foreign=false,cleanup=false;
        for(unsigned i=0;i<used_;++i){
            const auto& replacement=rows_[i];
            if(replacement.pairedRefusals()){
                if(replacement.fixtureOwned&&replacement.candidateToken&&
                    replacement.observedOwned&&replacement.moveReached)owned=true;
                if(!replacement.fixtureOwned)foreign=true;
            }
            cleanup|=replacement.fixtureOwned&&replacement.unsafeCleanupRefused&&
                replacement.cleanupDeleteReached&&!replacement.live;
        }
        out.looksConsistent=out.fault==Fault::None&&complete_&&out.cleanupAcknowledged&&
            noOwnedLive()&&owned&&foreign&&cleanup&&out.ownedReuses&&out.foreignReuses&&
            out.moves&&out.deletes&&out.retiredAfterDelete&&out.unsafeCleanupRefusals&&
            out.inFlightReuseRefusals&&out.unavailableRefusals;
        return out;
    }
};
} // namespace llct1::allocation_probe
