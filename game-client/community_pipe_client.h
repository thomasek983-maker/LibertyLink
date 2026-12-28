// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <span>
#include <optional>
#include <string_view>
#ifdef LLCT1_NATIVE_DOMAIN_FIXTURE
#include <algorithm>
#include "community_native_domain.h"
#endif

namespace llct1 {
struct Pose {
    float x{}, y{}, z{};
    bool valid() const noexcept {
        return std::isfinite(x) && std::isfinite(y) && std::isfinite(z)
            && std::abs(x) <= 100000.f && std::abs(y) <= 100000.f && std::abs(z) <= 100000.f;
    }
};
using ServerEpoch=std::array<std::uint8_t,16>;
struct PeerKey {
    ServerEpoch epoch{}; std::uint64_t generation{};
    bool valid() const noexcept {
        if(!generation)return false;
        for(auto byte:epoch)if(byte)return true;
        return false;
    }
    bool operator==(const PeerKey&)const=default;
};
struct Sample { std::uint8_t slot{}; std::uint32_t sequence{}; Pose pose{}; PeerKey key{}; };
struct Snapshot {
    std::array<Sample,3> samples{}; std::uint8_t count{};
    PeerKey self{}; // Valid only for explicitly negotiated CIP2/T.
};

inline void put_u32(std::uint8_t* d, std::uint32_t n) noexcept {
    for (unsigned i=0; i<4; ++i) d[i]=static_cast<std::uint8_t>(n>>(24-8*i));
}
inline std::uint32_t get_u32(const std::uint8_t* d) noexcept {
    return (std::uint32_t(d[0])<<24)|(std::uint32_t(d[1])<<16)|(std::uint32_t(d[2])<<8)|std::uint32_t(d[3]);
}
inline std::uint64_t get_u64(const std::uint8_t* d) noexcept {
    return (std::uint64_t(get_u32(d))<<32)|get_u32(d+4);
}
inline PeerKey decode_key(const std::uint8_t* ptr) noexcept {
    PeerKey result{};
    for(std::size_t i=0;i<16;++i)result.epoch[i]=ptr[i];
    result.generation=get_u64(ptr+16);
    return result;
}
inline bool encode_pose(Pose pose, std::array<std::uint8_t,13>& out) noexcept {
    if (!pose.valid()) return false;
    out[0]='P';
    put_u32(out.data()+1,std::bit_cast<std::uint32_t>(pose.x));
    put_u32(out.data()+5,std::bit_cast<std::uint32_t>(pose.y));
    put_u32(out.data()+9,std::bit_cast<std::uint32_t>(pose.z));
    return true;
}
inline bool decode_snapshot(std::span<const std::uint8_t> frame, Snapshot& output) noexcept {
    if (frame.size()<2 || frame[0]!='S' || frame[1]>3 || frame.size()!=2+17*std::size_t(frame[1]))
        return false;
    Snapshot result{}; result.count=frame[1]; unsigned seen=0;
    for (unsigned i=0; i<result.count; ++i) {
        const auto* row=frame.data()+2+17*i;
        const auto peer=row[0];
        if (peer>3 || (seen&(1u<<peer))) return false;
        seen|=1u<<peer;
        const auto seq=get_u32(row+1);
        Pose pose{std::bit_cast<float>(get_u32(row+5)),std::bit_cast<float>(get_u32(row+9)),
            std::bit_cast<float>(get_u32(row+13))};
        if (!seq || !pose.valid()) return false;
        result.samples[i]={peer,seq,pose};
    }
    output=result;
    return true;
}
// Generation wire is never implicitly accepted on a CIP1 connection.
inline bool decode_generation_snapshot(std::span<const std::uint8_t> frame,const PeerKey& self,Snapshot& output) noexcept {
    if(!self.valid()||frame.size()<2||frame[0]!='T'||frame[1]>3||frame.size()!=2+40*std::size_t(frame[1]))
        return false;
    Snapshot result{};result.self=self;result.count=frame[1];
    for(unsigned i=0;i<result.count;++i){
        const auto* row=frame.data()+2+40*i;
        const auto key=decode_key(row);
        const auto seq=get_u32(row+24);
        Pose pose{std::bit_cast<float>(get_u32(row+28)),std::bit_cast<float>(get_u32(row+32)),std::bit_cast<float>(get_u32(row+36))};
        if(!key.valid()||key.epoch!=self.epoch||key==self||!seq||!pose.valid())return false;
        for(unsigned j=0;j<i;++j)if(result.samples[j].key==key)return false;
        result.samples[i]={0,seq,pose,key};
    }
    output=result;
    return true;
}
struct SceneView {
    std::uint64_t tick{};
    std::uint16_t minute{};
    std::uint8_t weather{};
    bool operator==(const SceneView&)const=default;
};
// Explicit CWS2 private stage scene. Values are semantic, not engine-native
// weather IDs, and this codec performs no game effects.
inline bool decode_scene(std::span<const std::uint8_t> frame,const PeerKey& self,
                         const std::optional<SceneView>& previous,SceneView& output) noexcept {
    if(!self.valid()||frame.size()!=36||frame[0]!='w'||decode_key(frame.data()+1)!=self)return false;
    SceneView next{get_u64(frame.data()+25),
        std::uint16_t((std::uint16_t(frame[33])<<8)|frame[34]),frame[35]};
    if(next.tick>9223372036ULL||next.minute!=(480+(next.tick/2)%1440)%1440||next.weather!=(next.tick/360)%3||
       (previous&&(next.tick<previous->tick||(next.tick==previous->tick&&next!=*previous))))return false;
    output=next;return true;
}
inline bool valid_pipe_name(std::wstring_view name) noexcept {
    if (name.size()!=38 || name.substr(0,6)!=L"llct1-") return false;
    for (wchar_t c : name.substr(6)) if (!(c>=L'0'&&c<=L'9') && !(c>=L'a'&&c<=L'f')) return false;
    return true;
}
} // namespace llct1

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_ME
#define WIN32_LEAN_AND_ME
#endif
#include <windows.h>
#include <atomic>
#include <memory>
#include <new>
#include <string>
#include <cstring>

namespace llct1 {
// Synchronous API for an explicitly dedicated worker thread only. Overlapped
// I/O with bounded waits; never call from a game's frame or rendering thread.
class PipeClient {
    HANDLE pipe_=INVALID_HANDLE_VALUE;
    HANDLE stop_=nullptr; // borrowed, must outlive the dedicated worker
    inline static std::atomic_bool io_quarantined_{false};
    PeerKey self_{};
    bool generation_wire_=false;
    bool domain_fixture_=false;
    bool scene_fixture_=false;
    std::optional<SceneView> scene_;
    bool failed_=false;
    struct PendingIo {
        OVERLAPPED ov{};
        std::array<std::uint8_t,122> bytes{};
        DWORD moved=0;
        ~PendingIo(){if(ov.hEvent) CloseHandle(ov.hEvent);}
    };
    bool stopping() const noexcept {
        return stop_ && WaitForSingleObject(stop_,0)!=WAIT_TIMEOUT;
    }
    // farewell: the final one-byte leave. A stop request is the usual reason
    // for leaving, so it must not cancel this bounded write.
    bool exact(void* data, DWORD size, bool write, ULONGLONG deadline, bool farewell=false) noexcept {
        auto* p=static_cast<std::uint8_t*>(data);
        while(size) {
            if((!farewell&&stopping())||GetTickCount64()>=deadline||size>122||io_quarantined_.load()) return false;
            auto pending=std::unique_ptr<PendingIo>(new(std::nothrow) PendingIo{});
            if(!pending) return false;
            pending->ov.hEvent=CreateEventW(nullptr,TRUE,FALSE,nullptr);
            if(!pending->ov.hEvent) return false;
            if(write) std::memcpy(pending->bytes.data(),p,size);
            BOOL ok=write ? WriteFile(pipe_,pending->bytes.data(),size,&pending->moved,&pending->ov)
                          : ReadFile(pipe_,pending->bytes.data(),size,&pending->moved,&pending->ov);
            if(!ok && GetLastError()==ERROR_IO_PENDING) {
                const auto now=GetTickCount64();
                const DWORD wait=now>=deadline?0:static_cast<DWORD>(deadline-now);
                HANDLE events[]{pending->ov.hEvent,stop_};
                const DWORD result=WaitForMultipleObjects(stop_&&!farewell?2u:1u,events,FALSE,wait);
                if(result==WAIT_OBJECT_0)
                    ok=GetOverlappedResult(pipe_,&pending->ov,&pending->moved,FALSE);
                else {
                    CancelIoEx(pipe_,&pending->ov);
                    // Never let an unresponsive driver pin the worker forever.
                    // Keep the entire I/O buffer and OVERLAPPED alive until
                    // completion; if even closing the pipe cannot drain it,
                    // fail closed for this process and quarantine that one buffer.
                    if(WaitForSingleObject(pending->ov.hEvent,1000)==WAIT_OBJECT_0) {
                        GetOverlappedResult(pipe_,&pending->ov,&pending->moved,FALSE);
                    } else {
                        close();
                        if(WaitForSingleObject(pending->ov.hEvent,1000)!=WAIT_OBJECT_0) {
                            io_quarantined_.store(true);
                            (void)pending.release(); // OS process teardown owns the last outstanding I/O
                        }
                    }
                    return false;
                }
            }
            if(!ok||(!farewell&&stopping())||pending->moved==0||pending->moved>size) return false;
            if(!write) std::memcpy(p,pending->bytes.data(),pending->moved);
            p+=pending->moved;size-=pending->moved;
        }
        return true;
    }
public:
    explicit PipeClient(HANDLE stop=nullptr) noexcept : stop_(stop) {}
    PipeClient(const PipeClient&)=delete;
    PipeClient& operator=(const PipeClient&)=delete;
    ~PipeClient(){close();}
    void close() noexcept {
        if(pipe_!=INVALID_HANDLE_VALUE) {CloseHandle(pipe_);pipe_=INVALID_HANDLE_VALUE;}
    }
    bool connect(std::wstring_view name,DWORD launcherPid,bool generation_wire=false,bool domain_fixture=false,bool scene_fixture=false,bool official_preview=false) {
        close();failed_=false;self_={};generation_wire_=generation_wire;domain_fixture_=domain_fixture;
        scene_fixture_=scene_fixture;scene_.reset();
        if(scene_fixture_&&(!generation_wire_||domain_fixture_))return false;
        if(official_preview&&(!generation_wire_||!scene_fixture_||domain_fixture_))return false;
        if(domain_fixture_&&!generation_wire_)return false;
#ifndef LLCT1_NATIVE_DOMAIN_FIXTURE
        if(domain_fixture_)return false; // never admit CID2 in the production adapter
#endif
        if(stopping()||io_quarantined_.load()||!valid_pipe_name(name)||!launcherPid) return false;
        const std::wstring full=L"\\\\.\\pipe\\"+std::wstring(name);
        if(!WaitNamedPipeW(full.c_str(),2000)||stopping()) return false;
        pipe_=CreateFileW(full.c_str(),GENERIC_READ|GENERIC_WRITE,0,nullptr,OPEN_EXISTING,
            FILE_FLAG_OVERLAPPED|SECURITY_SQOS_PRESENT|SECURITY_IDENTIFICATION,nullptr);
        if(pipe_==INVALID_HANDLE_VALUE) return false;
        ULONG pid=0;
        std::array<std::uint8_t,4> tag{};
        if(!GetNamedPipeServerProcessId(pipe_,&pid)||pid!=launcherPid||
            !exact(tag.data(),DWORD(tag.size()),false,GetTickCount64()+(official_preview?35000:3000))||
            tag!=(scene_fixture_?std::array<std::uint8_t,4>{'C','W','S','2'}:std::array<std::uint8_t,4>{'C','I',static_cast<std::uint8_t>(domain_fixture?'D':'P'),static_cast<std::uint8_t>(generation_wire?'2':'1')})) {close();return false;}
        if(generation_wire_){
            std::array<std::uint8_t,24> key{};
            if(!exact(key.data(),DWORD(key.size()),false,GetTickCount64()+3000)){close();return false;}
            self_=decode_key(key.data());
            if(!self_.valid()){close();return false;}
        }
        return true;
    }
    // A failed exchange or scene read is terminal for poses, but leaves the
    // pipe open: the caller still owes the launcher an explicit leave().
    bool exchange(Pose pose,Snapshot& output,DWORD budget_ms=10000) noexcept {
        std::array<std::uint8_t,13> message{};
        if(pipe_==INVALID_HANDLE_VALUE||failed_||!encode_pose(pose,message)) return false;
        const auto deadline=GetTickCount64()+budget_ms;
        std::array<std::uint8_t,122> reply{};
        const DWORD row_size=generation_wire_?40u:17u;
        if(!exact(message.data(),DWORD(message.size()),true,deadline)||
           !exact(reply.data(),2,false,deadline)||reply[0]!=(generation_wire_?'T':'S')||reply[1]>3||
           (reply[1]&&!exact(reply.data()+2,row_size*reply[1],false,deadline))) {
            failed_=true;return false;
        }
        const auto bytes=std::span<const std::uint8_t>(reply.data(),2+row_size*reply[1]);
        if(!(generation_wire_?decode_generation_snapshot(bytes,self_,output):decode_snapshot(bytes,output))) {
            failed_=true;return false;
        }
        return true;
    }
    // Private scene-only fixture; no implicit negotiation, no world mutation.
    // Called on the dedicated IPC worker, never the main script callback.
    bool read_scene(SceneView& output,DWORD budget_ms=2000) noexcept {
        if(pipe_==INVALID_HANDLE_VALUE||failed_||!generation_wire_||!scene_fixture_||domain_fixture_)return false;
        std::uint8_t request='W';std::array<std::uint8_t,36> reply{};
        const auto until=GetTickCount64()+budget_ms;
        if(!exact(&request,1,true,until)||!exact(reply.data(),DWORD(reply.size()),false,until)||
           !decode_scene(reply,self_,scene_,output)){failed_=true;return false;}
        scene_=output;return true;
    }
#ifdef LLCT1_NATIVE_DOMAIN_FIXTURE
    // Dedicated CID2 worker fixture only. A generation-pinned stream has
    // one response at a time; never replay a failed or uncertain command.
    bool domain_exchange(const domain::Command& command,domain::MenuState& menu,domain::Status& status,
                         std::span<std::uint8_t> fixture_reply={},std::size_t* fixture_reply_size=nullptr) noexcept {
        domain::WireCommand wire{};
        const domain::Key key{self_.epoch,self_.generation};
        if(pipe_==INVALID_HANDLE_VALUE||!generation_wire_||!domain_fixture_||!menu.matches(key)){
            menu.close();return false;
        }
        // Optional capture is fixture-only, bounded and copies the exact
        // response already accepted by the existing MenuState guard.
        if(fixture_reply_size){
            *fixture_reply_size=0;
            if(fixture_reply.size()<domain::HeaderSize+domain::MaxBody)return false;
        }else if(!fixture_reply.empty())return false;
        if(!domain::encode(command,wire)||!menu.begin(command))return false;
        const auto until=GetTickCount64()+3000;
        std::array<std::uint8_t,domain::HeaderSize+domain::MaxBody> response{};
        std::size_t n=0;domain::Status received{};
        auto failed=[&]{menu.close();close();return false;};
        if(!exact(wire.bytes.data(),DWORD(wire.size),true,until)||
            !exact(response.data(),DWORD(domain::HeaderSize),false,until)||
            !domain::header(std::span<const std::uint8_t>(response.data(),domain::HeaderSize),key,command.op,n,received))return failed();
        for(std::size_t i=0;i<n;){
            const DWORD chunk=DWORD((n-i)>122?122:(n-i));
            if(!exact(response.data()+domain::HeaderSize+i,chunk,false,until))return failed();
            i+=chunk;
        }
        if(!menu.accept(std::span<const std::uint8_t>(response.data(),domain::HeaderSize+n),status))return failed();
        if(fixture_reply_size){
            *fixture_reply_size=domain::HeaderSize+n;
            std::copy_n(response.data(),*fixture_reply_size,fixture_reply.data());
        }
        return true;
    }
#endif
    // Valid at any time, also while the launcher still works on P or W: it
    // reads operations concurrently and treats an early Q as a cancel.
    // True means only that Q was written to the launcher, not that the server
    // closed the binding. The caller must not report more than that.
    bool leave() noexcept {
        if(pipe_==INVALID_HANDLE_VALUE)return false;
        std::uint8_t op='Q';
        const bool written=exact(&op,1,true,GetTickCount64()+1000,true);
        close();
        return written;
    }
};
} // namespace llct1
#endif
