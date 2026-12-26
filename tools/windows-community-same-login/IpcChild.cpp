// SPDX-License-Identifier: GPL-3.0-only
// Disposable native x86 AppContainer IPC primitive only; no game/module,
// network, named-pipe path lookup, token secrets or domain operations.
#include "community_pipe_client.h"
#include <cerrno>
#include <cstdlib>
#include <cwchar>
static_assert(sizeof(void*)==4,"Fixture must represent CE x86 process");
static unsigned long parse(const wchar_t* text){
  wchar_t* end=nullptr;errno=0;
  const auto value=std::wcstoul(text,&end,10);
  if(!value||value==0xfffffffful||errno||!end||*end||*text<L'0'||*text>L'9')ExitProcess(21);
  return value;
}
[[noreturn]] static void fail(unsigned code){ExitProcess(code);}
static void exact(HANDLE pipe,HANDLE stop,void* buffer,DWORD bytes,bool write){
  const auto deadline=GetTickCount64()+5000;
  auto* data=static_cast<unsigned char*>(buffer);
  while(bytes){
    if(WaitForSingleObject(stop,0)!=WAIT_TIMEOUT)fail(22);
    OVERLAPPED op{};DWORD done=0;
    op.hEvent=CreateEventW(nullptr,TRUE,FALSE,nullptr);
    if(!op.hEvent)fail(23);
    BOOL ok=write?WriteFile(pipe,data,bytes,&done,&op):ReadFile(pipe,data,bytes,&done,&op);
    if(!ok&&GetLastError()==ERROR_IO_PENDING){
      auto now=GetTickCount64(); HANDLE waits[]{op.hEvent,stop};
      if(now>=deadline||WaitForMultipleObjects(2,waits,FALSE,static_cast<DWORD>(deadline-now))!=WAIT_OBJECT_0)
        fail(24); // process exit drains all OS-owned pending buffers
      ok=GetOverlappedResult(pipe,&op,&done,FALSE);
    }
    if(!ok||!done||done>bytes)fail(25);
    CloseHandle(op.hEvent);data+=done;bytes-=done;
  }
}
int wmain(int argc,wchar_t** argv){
  if(argc!=5)return 20;
  HANDLE pipe=reinterpret_cast<HANDLE>(parse(argv[1]));
  HANDLE stop=reinterpret_cast<HANDLE>(parse(argv[2]));
  HANDLE omitted=reinterpret_cast<HANDLE>(parse(argv[3]));
  const DWORD parent=parse(argv[4]);
  DWORD flags=0;
  if(pipe==stop||pipe==omitted||stop==omitted||
     GetHandleInformation(omitted,&flags)||GetLastError()!=ERROR_INVALID_HANDLE)return 26;
  // Clear inheritance before any operation; fixed child creates no processes.
  if(!SetHandleInformation(pipe,HANDLE_FLAG_INHERIT,0)||!SetHandleInformation(stop,HANDLE_FLAG_INHERIT,0))return 27;
  // Recheck the same synthetic file boundary in the IPC-bearing child.
  HANDLE denied=CreateFileW(L"protected.canary",GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,0,nullptr);
  if(denied!=INVALID_HANDLE_VALUE||GetLastError()!=ERROR_ACCESS_DENIED)return 36;
  denied=CreateFileW(L"protected.canary",GENERIC_WRITE,FILE_SHARE_READ,nullptr,OPEN_EXISTING,0,nullptr);
  if(denied!=INVALID_HANDLE_VALUE||GetLastError()!=ERROR_ACCESS_DENIED)return 37;
  HANDLE control=CreateFileW(L"read.canary",GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,0,nullptr);
  if(control==INVALID_HANDLE_VALUE)return 38;
  char read[12]{};DWORD actual=0;
  if(!ReadFile(control,read,sizeof(read),&actual,nullptr)||actual!=12||std::memcmp(read,"read-control",12))return 39;
  CloseHandle(control);
  ULONG serverPid=0;
  if(!GetNamedPipeServerProcessId(pipe,&serverPid)||serverPid!=parent)return 28;
  if(WaitForSingleObject(stop,0)!=WAIT_TIMEOUT||SetEvent(stop)||GetLastError()!=ERROR_ACCESS_DENIED)return 29;
  std::array<std::uint8_t,28> greeting{};
  exact(pipe,stop,greeting.data(),DWORD(greeting.size()),false);
  if(greeting[0]!='C'||greeting[1]!='I'||greeting[2]!='P'||greeting[3]!='2')return 30;
  auto key=llct1::decode_key(greeting.data()+4);
  if(!key.valid()||key.generation!=1||key.epoch[0]!=1)return 31;
  std::array<std::uint8_t,13> p{};
  if(!llct1::encode_pose({1,2,3},p))return 32;
  exact(pipe,stop,p.data(),DWORD(p.size()),true);
  std::array<std::uint8_t,42> t{};
  exact(pipe,stop,t.data(),DWORD(t.size()),false);
  llct1::Snapshot snapshot{};
  if(!llct1::decode_generation_snapshot(t,key,snapshot)||snapshot.count!=1)return 33;
  const auto& peer=snapshot.samples[0];
  if(peer.key.generation!=2||peer.sequence!=1||peer.pose.x!=4||peer.pose.y!=5||peer.pose.z!=6)return 34;
  unsigned char ack=0x7e;
  exact(pipe,stop,&ack,1,true);
  if(WaitForSingleObject(stop,5000)!=WAIT_OBJECT_0)return 35;
  CloseHandle(pipe);CloseHandle(stop);return 0;
}
