#!/usr/bin/env python3
"""Exercise the actual generated draw-copy guard with synthetic Win32/MinHook stubs.

Usage: python3 tests/windows_draw_copy_guard_fixture.py <clean pinned iv-coop checkout>
Set CXX to a C++20 compiler supporting the usual clang++/g++ command-line flags.
Does not open a game binary, install a detour, or touch any running game.
"""
from pathlib import Path
import os, subprocess, sys, tempfile
ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'tools'))
import patch_engine

def main(repo):
    files=[repo/'src/sync/remote_players.cpp',repo/'src/dllmain.cpp',repo/'src/net/protocol.h',repo/'src/sync/remote_players.h']
    _,startup,_,_=patch_engine.transform(*(p.read_text(encoding='utf-8') for p in files))
    deferred=startup[startup.index('DWORD WINAPI llmp_deferred_start'):startup.index('// Runs inside DllMain')]
    guard=deferred.index('if(!model_swap::install_native_draw_copy_guard())')
    activation=deferred.index('coop::native_activate(direct)')
    assert guard < activation < deferred.index('native_hooks::on(') < deferred.index('script::install()')
    assert 'return 0;' in deferred[guard:activation]
    assert 'model_swap::install();' not in deferred
    assert startup.count('  model_swap::install();')==1
    original=(repo/'src/game/model_swap.cpp').read_text(encoding='utf-8')
    patched,header=patch_engine.transform_draw_copy_guard(original,(repo/'src/game/model_swap.h').read_text(encoding='utf-8'))
    def chunk(source,start,end):
        return source[source.index(start):source.index(end,source.index(start))]
    detour=chunk(patched,'constexpr std::uintptr_t kFnDrawListCopy =','// The render thread')
    assert detour==chunk(original,'constexpr std::uintptr_t kFnDrawListCopy =','// The render thread')
    install=chunk(patched,'bool install_native_draw_copy_guard()','namespace {\n// What the player carries')
    assert 'bool install_native_draw_copy_guard();' in header
    harness=r"""
#include <cassert>
#include <cstdint>
#include <cstring>
#include <iostream>
#define __cdecl
using LONG=long;
using DWORD=unsigned long;
using ULONGLONG=unsigned long long;
struct MEMORY_BASIC_INFORMATION { void* AllocationBase=nullptr; DWORD State=0,Type=0,Protect=0; };
constexpr DWORD MEM_COMMIT=0x1000,MEM_IMAGE=0x1000000,PAGE_GUARD=0x100,PAGE_EXECUTE=0x10,
 PAGE_EXECUTE_READ=0x20,PAGE_EXECUTE_READWRITE=0x40,PAGE_EXECUTE_WRITECOPY=0x80;
constexpr int MH_OK=0;
constexpr int kSupportedVersion=1;
int version=1,create_status=MH_OK,enable_status=MH_OK,remove_status=MH_OK,creates=0,enables=0,removes=0;
bool have_module=true,have_page=true,have_trampoline=true;
void* const image=reinterpret_cast<void*>(0x400000);
MEMORY_BASIC_INFORMATION map_page{image,MEM_COMMIT,MEM_IMAGE,PAGE_EXECUTE_READ};
int query_game_version(){return version;}
void* GetModuleHandleW(void*){return have_module?image:nullptr;}
size_t VirtualQuery(void*,MEMORY_BASIC_INFORMATION* dest,size_t n){*dest=map_page;return have_page?n:0;}
LONG InterlockedIncrement(volatile LONG* p){const auto n=*p+1;*p=n;return n;}
LONG InterlockedExchange(volatile LONG* p,LONG n){const auto old=*p;*p=n;return old;}
volatile LONG g_null_copies=0;
ULONGLONG clock_ms=10000;
ULONGLONG GetTickCount64(){return clock_ms;}
template<class T>T at_static(std::uintptr_t va){return reinterpret_cast<T>(va);}
const void* copied=nullptr;uint32_t copy_len=0;void* dest=nullptr;
void* original_copy(const void* src,uint32_t size,void* out){copied=src;copy_len=size;dest=out;return out;}
int MH_CreateHook(void* target,void*,void** orig){assert(target==reinterpret_cast<void*>(0x8DC9E0));++creates;if(create_status==MH_OK)*orig=have_trampoline?reinterpret_cast<void*>(&original_copy):nullptr;return create_status;}
int MH_EnableHook(void*){++enables;return enable_status;}
int MH_RemoveHook(void*){++removes;return remove_status;}
const char* MH_StatusToString(int){return "stub";}
namespace log{template<class...T>void error(const char*,T...){} template<class...T>void info(const char*,T...){} template<class...T>void warn(const char*,T...){}}
"""
    cases=r"""
int main(){
 version=0;assert(!install_native_draw_copy_guard()&&creates==0);version=1;
 have_module=false;assert(!install_native_draw_copy_guard()&&creates==0);have_module=true;
 have_page=false;assert(!install_native_draw_copy_guard()&&creates==0);have_page=true;
 map_page.Type=0;assert(!install_native_draw_copy_guard()&&creates==0);map_page.Type=MEM_IMAGE;
 map_page.Protect=PAGE_GUARD|PAGE_EXECUTE_READ;assert(!install_native_draw_copy_guard()&&creates==0);
 map_page.Protect=4;assert(!install_native_draw_copy_guard()&&creates==0);map_page.Protect=PAGE_EXECUTE_READ;
 create_status=9;assert(!install_native_draw_copy_guard()&&creates==1&&enables==0);create_status=MH_OK;
 have_trampoline=false;assert(!install_native_draw_copy_guard()&&removes==1&&enables==0);have_trampoline=true;
 enable_status=9;assert(!install_native_draw_copy_guard()&&removes==2&&enables==1&&!g_copy_orig);enable_status=MH_OK;
 assert(install_native_draw_copy_guard()&&enables==2&&g_copy_orig);
 char output{},nonzero=1;
 assert(draw_list_copy_detour(nullptr,0x370,&output)==&output&&copied==g_zeros&&copy_len==0x370&&dest==&output&&g_null_copies==1);
 for(unsigned i=0;i<0x370;i++)assert(static_cast<const uint8_t*>(copied)[i]==0);
 draw_list_copy_detour(&nonzero,1,&output);assert(copied==&nonzero&&copy_len==1&&g_null_copies==1);
 draw_list_copy_detour(nullptr,0,&output);assert(copied==nullptr&&g_null_copies==1);
 draw_list_copy_detour(nullptr,0x1001,&output);assert(copied==nullptr&&g_null_copies==1);
 report_native_draw_copy_guard();assert(g_null_copies==0);
 std::cout<<"Native deferred guard ordering, install failure, normal pass-through, exact 0x370 null-copy substitution, bounds and reporting passed\n";
}
"""
    with tempfile.TemporaryDirectory() as d:
        path=Path(d)/'fixture.cpp';path.write_text(harness+detour+install+cases,encoding='utf-8')
        output=Path(d)/('fixture.exe' if os.name=='nt' else 'fixture')
        subprocess.run([os.environ.get('CXX','clang++'),'-std=c++20','-Wall','-Wextra','-Werror',str(path),'-o',str(output)],check=True)
        subprocess.run([str(output)],check=True)
if __name__=='__main__':
    if len(sys.argv)!=2:sys.exit(__doc__)
    main(Path(sys.argv[1]).resolve())
