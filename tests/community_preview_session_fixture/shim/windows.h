// SPDX-License-Identifier: GPL-3.0-only
#pragma once
// Test-only POSIX stand-in for the few Win32 calls the Community client uses.
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <chrono>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#include <poll.h>
#include <fcntl.h>
#include <cstdlib>
#include <string>
#include <thread>
using HANDLE=void*;using DWORD=std::uint32_t;using ULONG=std::uint32_t;using BOOL=int;using ULONGLONG=std::uint64_t;
#define TRUE 1
#define FALSE 0
#define INVALID_HANDLE_VALUE ((HANDLE)-1)
enum:DWORD{WAIT_OBJECT_0=0,WAIT_TIMEOUT=258,ERROR_IO_PENDING=997,ERROR_FILE_NOT_FOUND=2,GENERIC_READ=1,GENERIC_WRITE=2,OPEN_EXISTING=3,FILE_FLAG_OVERLAPPED=4,SECURITY_SQOS_PRESENT=8,SECURITY_IDENTIFICATION=16,FILE_MAP_READ=4,PROCESS_QUERY_LIMITED_INFORMATION=1,SYNCHRONIZE=2};
struct FILETIME{DWORD dwLowDateTime,dwHighDateTime;};
struct OVERLAPPED{HANDLE hEvent=nullptr;};
struct Obj{std::mutex m;std::condition_variable c;bool on=false;int fd=-1;};
// One pending overlapped read per event, completed by the waiting thread.
struct Pending{int fd;void* to;DWORD size,*moved;bool ok=false,done=false;};
inline thread_local Pending g_pending{-1,nullptr,0,nullptr};inline thread_local DWORD g_error=ERROR_FILE_NOT_FOUND;
inline DWORD g_launcher=4242;
inline HANDLE CreateEventW(void*,BOOL,BOOL on,void*){auto*o=new Obj;o->on=on;return o;}
inline BOOL SetEvent(HANDLE h){auto*o=(Obj*)h;{std::lock_guard l(o->m);o->on=true;}o->c.notify_all();return 1;}
inline DWORD WaitForSingleObject(HANDLE h,DWORD ms){auto*o=(Obj*)h;std::unique_lock l(o->m);return o->c.wait_for(l,std::chrono::milliseconds(ms),[&]{return o->on;})?WAIT_OBJECT_0:WAIT_TIMEOUT;}
inline DWORD WaitForMultipleObjects(DWORD count,HANDLE*h,BOOL,DWORD ms){
  const auto until=std::chrono::steady_clock::now()+std::chrono::milliseconds(ms);
  for(;;){
    pollfd p{g_pending.fd,POLLIN,0};
    if(::poll(&p,1,2)>0){const auto got=::recv(g_pending.fd,g_pending.to,g_pending.size,0);g_pending.ok=got>0;*g_pending.moved=got>0?DWORD(got):0;g_pending.done=true;return WAIT_OBJECT_0;}
    if(count>1&&WaitForSingleObject(h[1],0)==WAIT_OBJECT_0)return WAIT_OBJECT_0+1;
    if(std::chrono::steady_clock::now()>=until)return WAIT_TIMEOUT;
  }
}
inline BOOL CloseHandle(HANDLE h){auto*o=(Obj*)h;if(o->fd>=0)::close(o->fd);delete o;return 1;}
inline ULONGLONG GetTickCount64(){return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();}
inline DWORD GetLastError(){return g_error;}
// The pipe name maps to a socket in LL_FIXTURE_DIR, so a stale name cannot connect.
inline int fixture_connect(const wchar_t* full){
  std::wstring w(full);w=w.substr(w.rfind(L'\\')+1);const std::string path=std::string(std::getenv("LL_FIXTURE_DIR"))+"/"+std::string(w.begin(),w.end());
  sockaddr_un a{};a.sun_family=AF_UNIX;if(path.size()>=sizeof a.sun_path)return -1;std::strcpy(a.sun_path,path.c_str());
  int fd=::socket(AF_UNIX,SOCK_STREAM,0);if(::connect(fd,(sockaddr*)&a,sizeof a)){::close(fd);return -1;}return fd;
}
inline BOOL WaitNamedPipeW(const wchar_t*,DWORD){return 1;}
inline HANDLE CreateFileW(const wchar_t* name,DWORD,DWORD,void*,DWORD,DWORD,void*){const int fd=fixture_connect(name);if(fd<0)return INVALID_HANDLE_VALUE;auto*o=new Obj;o->fd=fd;return o;}
inline BOOL GetNamedPipeServerProcessId(HANDLE,ULONG*p){*p=g_launcher;return 1;}
inline BOOL ReadFile(HANDLE h,void*b,DWORD n,DWORD*m,OVERLAPPED*){g_pending={((Obj*)h)->fd,b,n,m};g_error=ERROR_IO_PENDING;return 0;}
inline BOOL WriteFile(HANDLE h,const void*b,DWORD n,DWORD*m,OVERLAPPED*){auto r=::send(((Obj*)h)->fd,b,n,MSG_NOSIGNAL);*m=r>0?r:0;if(r<=0)g_error=109;return r>0;} // ERROR_BROKEN_PIPE
inline BOOL GetOverlappedResult(HANDLE,OVERLAPPED*,DWORD*,BOOL){return g_pending.ok;}
inline BOOL CancelIoEx(HANDLE,OVERLAPPED* o){SetEvent(o->hEvent);g_pending.ok=false;return 1;}
inline DWORD GetCurrentProcessId(){return 1;}
inline BOOL ProcessIdToSessionId(DWORD,DWORD*s){*s=1;return 1;}
inline HANDLE OpenProcess(DWORD,BOOL,DWORD){return new Obj;}
inline BOOL GetProcessTimes(HANDLE,FILETIME*c,FILETIME*,FILETIME*,FILETIME*){*c={7,0};return 1;}
inline int fixture_map(unsigned char* out){
  const int fd=::open((std::string(std::getenv("LL_FIXTURE_DIR"))+"/descriptor").c_str(),O_RDONLY);if(fd<0)return -1;
  const auto got=::read(fd,out,64);::close(fd);return got==64?0:-1;
}
inline HANDLE OpenFileMappingW(DWORD,BOOL,const wchar_t*){unsigned char b[64];g_error=ERROR_FILE_NOT_FOUND;return fixture_map(b)==0?new Obj:nullptr;}
inline const void* MapViewOfFile(HANDLE,DWORD,DWORD,DWORD,std::size_t){static unsigned char copy[64];return fixture_map(copy)==0?copy:nullptr;}
inline BOOL UnmapViewOfFile(const void*){return 1;}
#define VK_F10 0x79
inline short GetAsyncKeyState(int){return 0;}
