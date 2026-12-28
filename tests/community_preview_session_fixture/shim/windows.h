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
#include <unistd.h>
using HANDLE=void*;using DWORD=std::uint32_t;using ULONG=std::uint32_t;using BOOL=int;using ULONGLONG=std::uint64_t;
#define TRUE 1
#define FALSE 0
#define INVALID_HANDLE_VALUE ((HANDLE)-1)
enum:DWORD{WAIT_OBJECT_0=0,WAIT_TIMEOUT=258,ERROR_IO_PENDING=997,ERROR_FILE_NOT_FOUND=2,GENERIC_READ=1,GENERIC_WRITE=2,OPEN_EXISTING=3,FILE_FLAG_OVERLAPPED=4,SECURITY_SQOS_PRESENT=8,SECURITY_IDENTIFICATION=16,FILE_MAP_READ=4,PROCESS_QUERY_LIMITED_INFORMATION=1,SYNCHRONIZE=2};
struct FILETIME{DWORD dwLowDateTime,dwHighDateTime;};
struct OVERLAPPED{HANDLE hEvent=nullptr;};
struct Obj{std::mutex m;std::condition_variable c;bool on=false;int fd=-1;};
inline std::atomic<int> g_client_fd{-1};inline DWORD g_launcher=4242;
inline HANDLE CreateEventW(void*,BOOL,BOOL on,void*){auto*o=new Obj;o->on=on;return o;}
inline BOOL SetEvent(HANDLE h){auto*o=(Obj*)h;{std::lock_guard l(o->m);o->on=true;}o->c.notify_all();return 1;}
inline DWORD WaitForSingleObject(HANDLE h,DWORD ms){auto*o=(Obj*)h;std::unique_lock l(o->m);return o->c.wait_for(l,std::chrono::milliseconds(ms),[&]{return o->on;})?WAIT_OBJECT_0:WAIT_TIMEOUT;}
inline DWORD WaitForMultipleObjects(DWORD,HANDLE*h,BOOL,DWORD ms){return WaitForSingleObject(h[0],ms);}
inline BOOL CloseHandle(HANDLE h){auto*o=(Obj*)h;if(o->fd>=0)::close(o->fd);delete o;return 1;}
inline ULONGLONG GetTickCount64(){return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();}
inline DWORD GetLastError(){return ERROR_FILE_NOT_FOUND;}
inline BOOL WaitNamedPipeW(const wchar_t*,DWORD){return g_client_fd>=0;}
inline HANDLE CreateFileW(const wchar_t*,DWORD,DWORD,void*,DWORD,DWORD,void*){auto*o=new Obj;o->fd=g_client_fd.exchange(-1);return o;}
inline BOOL GetNamedPipeServerProcessId(HANDLE,ULONG*p){*p=g_launcher;return 1;}
inline BOOL ReadFile(HANDLE h,void*b,DWORD n,DWORD*m,OVERLAPPED*){auto r=::recv(((Obj*)h)->fd,b,n,0);*m=r>0?r:0;return r>0;}
inline BOOL WriteFile(HANDLE h,const void*b,DWORD n,DWORD*m,OVERLAPPED*){auto r=::send(((Obj*)h)->fd,b,n,MSG_NOSIGNAL);*m=r>0?r:0;return r>0;}
inline BOOL GetOverlappedResult(HANDLE,OVERLAPPED*,DWORD*,BOOL){return 1;}
inline BOOL CancelIoEx(HANDLE,OVERLAPPED*){return 1;}
inline DWORD GetCurrentProcessId(){return 1;}
inline BOOL ProcessIdToSessionId(DWORD,DWORD*s){*s=1;return 1;}
inline HANDLE OpenProcess(DWORD,BOOL,DWORD){return new Obj;}
inline BOOL GetProcessTimes(HANDLE,FILETIME*c,FILETIME*,FILETIME*,FILETIME*){*c={7,0};return 1;}
inline std::mutex g_map_lock;inline bool g_map_live=false;inline unsigned char g_map[64]{};
inline HANDLE OpenFileMappingW(DWORD,BOOL,const wchar_t*){std::lock_guard l(g_map_lock);return g_map_live?new Obj:nullptr;}
inline const void* MapViewOfFile(HANDLE,DWORD,DWORD,DWORD,std::size_t){std::lock_guard l(g_map_lock);static unsigned char copy[64];std::memcpy(copy,g_map,64);return copy;}
inline BOOL UnmapViewOfFile(const void*){return 1;}
#define VK_F10 0x79
inline short GetAsyncKeyState(int){return 0;}
