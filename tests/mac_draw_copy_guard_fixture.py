#!/usr/bin/env python3
"""Audit exact pinned CRT patch and optionally the locally generated 1.0.8.0 callsite."""
import pathlib, subprocess, sys, tempfile, os
root=pathlib.Path(__file__).resolve().parents[1]
sys.path.insert(0,str(root/'tools'))
from patch_mac_draw_guard import transform
upstream=pathlib.Path(sys.argv[1])
original=subprocess.check_output(['git','-C',str(upstream),'show','HEAD:src/crt_math.cpp'])
patched=transform(original)
assert 'std::memset(GPtr(dst), 0, n)' in patched
assert 'else if (n) std::memmove(GPtr(dst), GPtr(src), n)' in patched
assert 'Rd32(c.esp)' in patched and 'QueryProt(page)' in patched
assert 'c.eax = dst;\n  c.esp += 4;' in patched
try:transform(original+b'\n')
except ValueError:pass
else:raise AssertionError('Modified source accepted')
if len(sys.argv)>2:
    generated=pathlib.Path(sys.argv[2]).read_text()
    function=generated.split('void f_00863230(::recomp::Ctx& c) {',1)[1].split('\n}\n',1)[0]
    for anchor in ('// 00863283 push edi','// 00863284 push esi','// 00863285 push eax','// 00863286 call 0x00CF52B0','0x86328Bu'):
        assert anchor in function,anchor
    caller=generated.split('void f_008633A0(::recomp::Ctx& c) {',1)[1].split('\n}\n',1)[0]
    assert '// 00863454 mov dword ptr [ebp+0x88], 0x370' in caller
    assert '// 0086345E call 0x00863230' in caller
print('Mac draw-copy transform and audited callsite passed')

# Exercise the exact transformed implementation with a synthetic guest memory
# provider. A null/invalid access throws instead of triggering a signal.
with tempfile.TemporaryDirectory() as temporary:
    temp=pathlib.Path(temporary)
    (temp/'runtime').mkdir()
    (temp/'runtime/lifted.h').write_text('#pragma once\n')
    (temp/'runtime/runtime.h').write_text(r"""#pragma once
#include <array>
#include <cstdint>
#include <cstring>
#include <stdexcept>
namespace recomp {
struct Ctx { uint32_t esp=0,eax=0;std::array<std::array<unsigned char,16>,16> xmm{}; };
enum class Prot : unsigned { None=0, R=1, W=2, RW=3 };
struct Memory {
 std::array<unsigned char,0x20000> bytes{};
 bool second_writable=true;
 uint64_t size()const{return bytes.size();}
 bool IsCommitted(uint64_t a)const{return a>=0x10000&&a<0x12000;}
 Prot QueryProt(uint64_t a)const{return a==0x10000||(a==0x11000&&second_writable)?Prot::RW:Prot::R;}
};
struct Process {Memory mem;};inline Process instance;inline Process* g_proc=&instance;
inline uint8_t* GPtr(uint32_t a){if(!a||a>=g_proc->mem.size())throw std::runtime_error("bad guest address");return g_proc->mem.bytes.data()+a;}
inline uint32_t Rd32(uint32_t a){uint32_t x;std::memcpy(&x,GPtr(a),4);return x;}
inline void Wr32(uint32_t a,uint32_t x){std::memcpy(GPtr(a),&x,4);}
}
""")
    (temp/'crt_math.cpp').write_text(patched)
    (temp/'fixture.cpp').write_text(r"""#include "runtime/runtime.h"
#include <cassert>
#include <cstdlib>
#include <algorithm>
namespace recomp::gen {
void f_00CF52B0(Ctx&);
void f_00CF59F9_lifted(Ctx&){} void f_00CF5841_lifted(Ctx&){}
void f_00CF99C0_lifted(Ctx&){} void f_00CF6861_lifted(Ctx&){}
void f_00CF7456_lifted(Ctx&){} void f_00CF7930_lifted(Ctx&){}
}
using namespace recomp;
int main(int argc,char**){
 if(argc==1)setenv("LLMP_NATIVE_HOST","127.0.0.1",1);else unsetenv("LLMP_NATIVE_HOST");
 Ctx c;auto fixture=[&](uint32_t caller,uint32_t d,uint32_t s,uint32_t n){
  c.esp=0x2000;c.eax=0xaabbccdd;
  Wr32(c.esp,caller);Wr32(c.esp+4,d);Wr32(c.esp+8,s);Wr32(c.esp+12,n);
 };
 auto failed=[&](){try{gen::f_00CF52B0(c);}catch(const std::runtime_error&){return true;}return false;};
 constexpr uint32_t site=0x0086328B,n=0x370,dst=0x10f00;
 std::memset(GPtr(dst),0x6A,n);
 fixture(site,dst,0,n);
 if(argc==1){
  gen::f_00CF52B0(c);
  assert(c.esp==0x2004&&c.eax==dst);
  assert(std::all_of(GPtr(dst),GPtr(dst)+n,[](uint8_t b){return b==0;}));
 }else{assert(failed());return 0;}
 // Normal copy and overlap still use the original CRT semantics.
 std::memcpy(GPtr(0x10200),"abcde",5);
 fixture(site,0x10201,0x10200,4);gen::f_00CF52B0(c);
 assert(std::memcmp(GPtr(0x10200),"aabcd",5)==0&&c.eax==0x10201&&c.esp==0x2004);
 fixture(site+1,dst,0,n);assert(failed());
 fixture(site,0,0,n);assert(failed());
 fixture(site,dst,0,n-1);assert(failed());
 g_proc->mem.second_writable=false;fixture(site,dst,0,n);assert(failed());
 // Zero-length CRT calls perform no memory access.
 fixture(site,0,0,0);gen::f_00CF52B0(c);assert(c.eax==0&&c.esp==0x2004);
}
""")
    exe=temp/'fixture'
    subprocess.run([os.environ.get('CXX','c++'),'-std=c++17','-Wall','-Wextra','-Werror','-I'+str(temp),'-I'+str(root/'game-adapters/liberty-pro-max'),str(temp/'crt_math.cpp'),str(temp/'fixture.cpp'),'-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
    subprocess.run([str(exe),'offline'],check=True)
print('Exact CRT wrapper: LAN zero-fill, pass-through and failure paths passed')
