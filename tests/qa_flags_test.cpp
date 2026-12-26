// SPDX-License-Identifier: GPL-3.0-only
#include "../game-adapters/liberty-pro-max/llmp_qa_flags.h"
#undef NDEBUG
#include <cassert>
#include <cstdio>
#include <map>
#include <sstream>
int main(){
 std::map<std::string,std::string> got;
 auto load=[&](const char* text){got.clear();std::istringstream in(text);return llmp_native::load_qa_switches(in,[&](const std::string& k,const std::string& v){got[k]=v;});};
 assert(load("")==0&&got.empty());
 assert(load("# test\r\nLLMP_SYNC_HOST_WORLD=1\r\nLLMP_WINDOWS_REPLICA_MODE=full\r\n")==2&&got.size()==2&&got["LLMP_WINDOWS_REPLICA_MODE"]=="full");
 for(const char* bad:{"LLMP_SYNC_HOST_WORLD=1\nPATH=x\n","LLMP_SYNC_HOST_WORLD=0\n","LLMP_SYNC_HOST_WORLD=1\nLLMP_SYNC_HOST_WORLD=1\n",
   "LLMP_HOST_STORY_GUARD=0\n","LLCT1_MODE=1\n","LLMP_SYNC_MISSION_COMBAT=1\n","LLMP_NATIVE_HOST=1\n","LLMP_SYNC_HOST_WORLD\n","LLMP_WINDOWS_REPLICA_MODE=1\n"})
  assert(load(bad)==-1&&got.empty());
 assert(load(std::string(97,'#').c_str())==-1);
 std::puts("qa switch file: allowlist, all-or-nothing, no guard or network override PASS");
}
