// SPDX-License-Identifier: GPL-3.0-only
// Portable replacement for GrandCoopIV's src/client/iv_hooks.hpp. The upstream
// file finds natives, pools and game memory by Windows addresses; none of that
// is here. Upstream sync code only reaches the game through InvokeNative().
#pragma once
#include <chrono>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <type_traits>
#include <unordered_map>
#include <vector>

namespace gciv {
struct Vec3Native {float x,y,z;}; // same layout as upstream
// One script native argument. Out and Text point into OUR memory: a platform
// host copies them through guest memory where the two differ (Mac).
struct NativeArg {
    enum class Kind : uint8_t { Word, Out, Text } kind=Kind::Word;
    uint32_t word=0;    // Word: raw 32 bits
    void* data=nullptr; // Out: read before and written after the call
    uint32_t size=0;    // Out: bytes
};
// Implemented once per platform. Script thread only.
class NativeHost {
public:
    virtual ~NativeHost()=default;
    virtual bool has(uint32_t hash)=0;
    virtual uint32_t call(uint32_t hash,NativeArg* args,uint32_t count)=0;
    // Verified script handles only; leaving them empty is always safe.
    virtual void peds(std::vector<int32_t>& out){out.clear();}
    virtual void vehicles(std::vector<int32_t>& out){out.clear();}
    // Unknown must be reported as ambient=false: "do not touch".
    virtual bool ambient(int32_t){return false;}
    virtual uint32_t free_memory_mb(){return 2048;}
    virtual uint32_t now_ms(){
        return uint32_t(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count());
    }
    virtual void log(const char*){}
    // Creation gates. Both stay closed until the platform's own allocation
    // proof opens them; a refused creation is an ordinary failed creation.
    bool may_create_peds=false,may_create_cars=false;
    // Ownership ledger. Only what this port created itself may be changed,
    // deleted or released, whatever handle upstream code passes.
    struct Owned {uint32_t model=0,verified=0;bool lost=false;};
    std::unordered_map<int32_t,Owned> own_peds,own_cars,own_blips;
    uint32_t refused=0;
};
class Logger {
public:
    static Logger& Instance(){static Logger value;return value;}
    inline void Log(const char* format,...);
};
#define GCIV_LOG(...) ::gciv::Logger::Instance().Log(__VA_ARGS__)

class IVHooks {
    NativeHost* host_=nullptr;

    template<class T>static NativeArg pack(T value){
        NativeArg a;
        if constexpr(std::is_pointer_v<T>){
            using V=std::remove_cv_t<std::remove_pointer_t<T>>;
            a.data=const_cast<V*>(value);
            if constexpr(std::is_same_v<V,char>)a.kind=NativeArg::Kind::Text;
            else {a.kind=NativeArg::Kind::Out;a.size=sizeof(V);}
        }else{
            static_assert(sizeof(T)<=4,"script natives take 32-bit arguments");
            if constexpr(std::is_integral_v<T>||std::is_enum_v<T>)a.word=uint32_t(value);
            else std::memcpy(&a.word,&value,sizeof value);
        }
        return a;
    }
    uint32_t raw(uint32_t hash,NativeArg* args,uint32_t count){return host_->call(hash,args,count);}
    bool exists(uint32_t hash,int32_t handle){NativeArg a;a.word=uint32_t(handle);return handle&&(raw(hash,&a,1)&0xffu)!=0;}
    static int32_t& handle(NativeArg& a){return *static_cast<int32_t*>(a.data);}

    static constexpr uint32_t CharExists=0x46531797u,CarExists=0x67A42263u,BlipExists=0x590A6FF4u;
    struct Rule {uint32_t hash;uint8_t arg;char kind,act;};
    // act: + creates, - deletes, ~ gives back to the game, ! changes it
    static const Rule* rule(uint32_t hash){
        static constexpr Rule rules[]={
#include "ownership_rules.inc"
        };
        for(const auto& r:rules)if(r.hash==hash)return &r;
        return nullptr;
    }
    std::unordered_map<int32_t,NativeHost::Owned>& owned(char kind){return kind=='p'?host_->own_peds:kind=='c'?host_->own_cars:host_->own_blips;}
    static uint32_t exists_hash(char kind){return kind=='p'?CharExists:kind=='c'?CarExists:BlipExists;}

    uint32_t model(char kind,int32_t h){
        if(kind=='b')return 1;
        uint32_t value=0;NativeArg a[2];a[0].word=uint32_t(h);a[1].kind=NativeArg::Kind::Out;a[1].data=&value;a[1].size=4;
        raw(kind=='p'?0x0A3D60CEu:0x5FF84497u,a,2);return value;
    }
    // Is this number still the very object we created? The game may have removed
    // it and given the number to somebody else. Checked once per millisecond
    // stamp; an object once lost never becomes ours again.
    bool ours(char kind,int32_t h){
        auto& set=owned(kind);const auto it=set.find(h);
        if(it==set.end()||it->second.lost)return false;
        const uint32_t now=host_->now_ms();
        if(it->second.verified==now&&now)return true;
        if(!exists(exists_hash(kind),h)){set.erase(it);return false;}
        if(model(kind,h)!=it->second.model){it->second.lost=true;return false;}
        it->second.verified=now;return true;
    }
    uint32_t guarded(uint32_t hash,NativeArg* args,uint32_t count){
        // Upstream asks "does my copy still exist?". For a number that now
        // belongs to somebody else the honest answer is no; it then respawns.
        for(const char kind:{'p','c','b'})if(hash==exists_hash(kind)&&count==1){
            const int32_t h=int32_t(args[0].word);auto& set=owned(kind);const auto it=set.find(h);
            if(it==set.end())break;
            if(it->second.lost){if(!exists(hash,h))set.erase(it);return 0;}
            return ours(kind,h)?1:0;
        }
        const auto* r=rule(hash);
        if(!r||r->arg>=count)return raw(hash,args,count);
        auto& set=owned(r->kind);auto& arg=args[r->arg];
        const bool by_pointer=arg.kind==NativeArg::Kind::Out;
        if(r->act=='+'){
            if(by_pointer)handle(arg)=0;
            if((r->kind=='p'&&!host_->may_create_peds)||(r->kind=='c'&&!host_->may_create_cars)){++host_->refused;return 0;}
            const auto result=raw(hash,args,count);
            const int32_t made=by_pointer?handle(arg):int32_t(result);
            if(made>0&&exists(exists_hash(r->kind),made))set[made]={model(r->kind,made),0,false};
            else if(by_pointer)handle(arg)=0;
            return result;
        }
        const int32_t target=by_pointer?handle(arg):int32_t(arg.word);
        // Upstream also "deletes" vanished handles to free a script slot. The
        // number can be somebody else's by then, so that never reaches the game.
        if(!ours(r->kind,target)){
            if(target)++host_->refused;
            if(by_pointer)handle(arg)=0;
            return 0;
        }
        const auto result=raw(hash,args,count);
        if(r->act=='!')return result;
        if(r->act=='~'||!exists(exists_hash(r->kind),target))set.erase(target);
        return result;
    }
public:
    static IVHooks& Instance(){static IVHooks value;return value;}
    void SetHost(NativeHost* host){host_=host;}
    NativeHost* Host()const{return host_;}
    template<typename R,typename... Args>R InvokeNative(uint32_t hash,Args... args){
        uint32_t value=0;
        if(host_&&host_->has(hash)){
            NativeArg packed[sizeof...(Args)+1]{pack(args)...};
            value=guarded(hash,packed,uint32_t(sizeof...(Args)));
        }
        if constexpr(std::is_same_v<R,bool>)return (value&0xffu)!=0;
        else if constexpr(!std::is_void_v<R>){
            static_assert(sizeof(R)<=4);R result{};std::memcpy(&result,&value,sizeof result);return result;
        }
    }
    // For adapters: what may be read, hidden from their own scans, or audited.
    bool OwnsPed(int32_t h)const{return host_&&host_->own_peds.count(h)&&!host_->own_peds.at(h).lost;}
    bool OwnsVehicle(int32_t h)const{return host_&&host_->own_cars.count(h)&&!host_->own_cars.at(h).lost;}

    // Upstream interface. No pool, address or offset is available here.
    void GetRawPedHandles(std::vector<int32_t>& out){out.clear();if(host_)host_->peds(out);}
    void GetRawVehicleHandles(std::vector<int32_t>& out){out.clear();if(host_)host_->vehicles(out);}
    bool IsValidPedHandle(int32_t h)const{return h>0;}
    bool IsValidVehicleHandle(int32_t h)const{return h>0;}
    bool IsPedAmbient(int32_t h){return host_&&!OwnsPed(h)&&host_->ambient(h);}
    size_t PedPoolUsed(){std::vector<int32_t> all;GetRawPedHandles(all);return all.size();}
    // The upstream build clears a "waiting for collision" bit in game memory.
    // Here only the following FREEZE_CHAR_POSITION(false) native remains.
    bool ClearPedWaitingForCollision(int32_t){return false;}
    bool ClearVehicleWaitingForCollision(int32_t){return false;}
    const uint8_t* PedAddress(int32_t)const{return nullptr;}
    const uint8_t* VehicleAddress(int32_t,uint32_t=0)const{return nullptr;}
    int32_t GetCurrentEpisodeMemory(int32_t unknown=0)const{return unknown;}
    void SetTickPhase(const char*){}
};
inline void Logger::Log(const char* format,...){
    auto* host=IVHooks::Instance().Host();if(!host)return;
    char line[512];va_list list;va_start(list,format);std::vsnprintf(line,sizeof line,format,list);va_end(list);host->log(line);
}
// Upstream uses the Win32 clock unqualified; every platform takes the host's.
inline uint32_t GetTickCount(){auto* host=IVHooks::Instance().Host();return host?host->now_ms():0;}
}
