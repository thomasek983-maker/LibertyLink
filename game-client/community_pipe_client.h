// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <span>
#include <string_view>

namespace llct1 {
struct Pose {
    float x{}, y{}, z{};
    bool valid() const noexcept {
        return std::isfinite(x) && std::isfinite(y) && std::isfinite(z)
            && std::abs(x) <= 100000.f && std::abs(y) <= 100000.f && std::abs(z) <= 100000.f;
    }
};
struct Sample { std::uint8_t slot{}; std::uint32_t sequence{}; Pose pose{}; };
struct Snapshot { std::array<Sample,3> samples{}; std::uint8_t count{}; };

inline void put_u32(std::uint8_t* d, std::uint32_t n) noexcept {
    for (unsigned i=0; i<4; ++i) d[i]=static_cast<std::uint8_t>(n>>(24-8*i));
}
inline std::uint32_t get_u32(const std::uint8_t* d) noexcept {
    return (std::uint32_t(d[0])<<24)|(std::uint32_t(d[1])<<16)|(std::uint32_t(d[2])<<8)|std::uint32_t(d[3]);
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
    struct PendingIo {
        OVERLAPPED ov{};
        std::array<std::uint8_t,53> bytes{};
        DWORD moved=0;
        ~PendingIo(){if(ov.hEvent) CloseHandle(ov.hEvent);}
    };
    bool stopping() const noexcept {
        return stop_ && WaitForSingleObject(stop_,0)!=WAIT_TIMEOUT;
    }
    bool exact(void* data, DWORD size, bool write, ULONGLONG deadline) noexcept {
        auto* p=static_cast<std::uint8_t*>(data);
        while(size) {
            if(stopping()||GetTickCount64()>=deadline||size>53||io_quarantined_.load()) return false;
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
                const DWORD result=WaitForMultipleObjects(stop_?2u:1u,events,FALSE,wait);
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
            if(!ok||stopping()||pending->moved==0||pending->moved>size) return false;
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
    bool connect(std::wstring_view name,DWORD launcherPid) {
        close();
        if(stopping()||io_quarantined_.load()||!valid_pipe_name(name)||!launcherPid) return false;
        const std::wstring full=L"\\\\.\\pipe\\"+std::wstring(name);
        if(!WaitNamedPipeW(full.c_str(),2000)||stopping()) return false;
        pipe_=CreateFileW(full.c_str(),GENERIC_READ|GENERIC_WRITE,0,nullptr,OPEN_EXISTING,
            FILE_FLAG_OVERLAPPED|SECURITY_SQOS_PRESENT|SECURITY_IDENTIFICATION,nullptr);
        if(pipe_==INVALID_HANDLE_VALUE) return false;
        ULONG pid=0;
        std::array<std::uint8_t,4> tag{};
        if(!GetNamedPipeServerProcessId(pipe_,&pid)||pid!=launcherPid||
            !exact(tag.data(),DWORD(tag.size()),false,GetTickCount64()+3000)||
            tag!=std::array<std::uint8_t,4>{'C','I','P','1'}) {close();return false;}
        return true;
    }
    bool exchange(Pose pose,Snapshot& output) noexcept {
        std::array<std::uint8_t,13> message{};
        if(pipe_==INVALID_HANDLE_VALUE||!encode_pose(pose,message)) return false;
        const auto deadline=GetTickCount64()+10000;
        std::array<std::uint8_t,53> reply{};
        if(!exact(message.data(),DWORD(message.size()),true,deadline)||
           !exact(reply.data(),2,false,deadline)||reply[0]!='S'||reply[1]>3||
           (reply[1]&&!exact(reply.data()+2,17u*reply[1],false,deadline))||
           !decode_snapshot(std::span<const std::uint8_t>(reply.data(),2+17u*reply[1]),output)) {
            close();return false;
        }
        return true;
    }
    void leave() noexcept {
        if(pipe_!=INVALID_HANDLE_VALUE) {
            std::uint8_t op='Q';
            exact(&op,1,true,GetTickCount64()+1000);
            close();
        }
    }
};
} // namespace llct1
#endif
