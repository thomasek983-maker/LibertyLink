// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <array>
#include <atomic>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <string_view>
#include <sys/stat.h>
#include <limits.h>
#include <fcntl.h>
#include <unistd.h>

namespace llmp_save_audit {
enum class Route { Irrelevant, LocalProfile, IsolatedShape, OutsideExpected, Unverified };
inline constexpr std::string_view relative_profile=
 "drive_c/Documents and Settings/Player/Local Settings/Application Data/Rockstar Games/GTA IV/savegames/user_ee000000deadc0de/";
inline bool enabled(){const char* v=std::getenv("LLMP_SAVE_AUDIT");return v&&std::strcmp(v,"1")==0;}
inline char lower(char c){return c>='A'&&c<='Z'?char(c-'A'+'a'):c;}
inline bool equal_fold(std::string_view a,std::string_view b){
 if(a.size()!=b.size())return false;
 for(size_t i=0;i<a.size();++i)if(lower(a[i])!=lower(b[i]))return false;
 return true;
}
inline std::string_view basename(std::string_view p){const auto n=p.find_last_of("/\\");return n==p.npos?p:p.substr(n+1);}
inline bool slot_name(std::string_view name){
 return name.size()==7&&equal_fold(name.substr(0,5),"SGTA4")&&name[5]>='0'&&name[5]<='9'&&name[6]>='0'&&name[6]<='9'&&(name[5]-'0')*10+(name[6]-'0')<=14;
}
inline bool uuid_name(std::string_view s){
 if(s.size()!=36)return false;
 for(size_t i=0;i<s.size();++i){
  if(i==8||i==13||i==18||i==23){if(s[i]!='-')return false;}
  else if(!((s[i]>='0'&&s[i]<='9')||(lower(s[i])>='a'&&lower(s[i])<='f')))return false;
 }
 return true;
}
inline bool guest_shape(std::string_view canonical_xdg){
 const auto n=canonical_xdg.find_last_of('/');return n!=canonical_xdg.npos&&uuid_name(canonical_xdg.substr(n+1))&&basename(canonical_xdg.substr(0,n))=="guest-sessions";
}
inline bool within_profile(std::string_view data,std::string_view file){
 if(data.empty()||data.front()!='/'||file.size()<=data.size()||file.substr(0,data.size())!=data||file[data.size()]!='/')return false;
 auto rel=file.substr(data.size()+1);
 return rel.size()==relative_profile.size()+7&&equal_fold(rel.substr(0,relative_profile.size()),relative_profile)&&slot_name(rel.substr(relative_profile.size()));
}
// Canonical names and inode/link evidence only. No path is returned or emitted.
inline Route classify(std::string_view canonical_data,std::string_view canonical_xdg,std::string_view supplied_hint,std::string_view actual,bool metadata_valid,bool sync_off,bool configured_guest_shape){
 if(!slot_name(basename(actual))&&!slot_name(basename(supplied_hint)))return Route::Irrelevant;
 if(!metadata_valid||canonical_data.empty()||actual.empty())return Route::Unverified;
 if(!within_profile(canonical_data,actual))return Route::OutsideExpected;
 if(slot_name(basename(supplied_hint))&&!equal_fold(basename(supplied_hint),basename(actual)))return Route::OutsideExpected;
 if(configured_guest_shape){
  if(!guest_shape(canonical_xdg)||!sync_off||canonical_data!=std::string(canonical_xdg)+"/gtaiv")return Route::Unverified;
  return Route::IsolatedShape;
 }
 return Route::LocalProfile;
}
inline std::string canonical(const char* path){
 if(!path||!*path||*path!='/')return {};
 std::array<char,PATH_MAX> real{};return realpath(path,real.data())?std::string(real.data()):std::string{};
}
inline Route opened(int fd,std::string_view hint,const std::string& data){
 if(!enabled())return Route::Irrelevant;
 const int saved_errno=errno;
 struct stat fdstat{},namestat{};std::string actual;
#if defined(__APPLE__) && defined(F_GETPATH)
 std::array<char,PATH_MAX> path{};if(fd>=0&&fcntl(fd,F_GETPATH,path.data())==0)actual=canonical(path.data());
#endif
 const char* x=std::getenv("XDG_DATA_HOME");
 const char* sync=std::getenv("GTAIV_SAVE_SYNC");
 const auto real_data=canonical(data.c_str()),real_xdg=canonical(x);
 const bool shape=x&&guest_shape(x);
 const bool metadata=fd>=0&&!actual.empty()&&fstat(fd,&fdstat)==0&&stat(actual.c_str(),&namestat)==0&&S_ISREG(fdstat.st_mode)&&fdstat.st_nlink==1&&fdstat.st_dev==namestat.st_dev&&fdstat.st_ino==namestat.st_ino;
 const Route route=classify(real_data,real_xdg,hint,actual,metadata,sync&&std::strcmp(sync,"0")==0,shape);
 errno=saved_errno;return route;
}
inline const char* name(Route r){
 switch(r){case Route::LocalProfile:return "local-profile";case Route::IsolatedShape:return "guest-tree-fd";case Route::OutsideExpected:return "outside-expected";case Route::Unverified:return "unverified";default:return "irrelevant";}
}
enum class Operation { ReadOpen, WriteOpen, Write, Truncate, CopyWrite };
inline const char* name(Operation e){switch(e){case Operation::ReadOpen:return "read-open";case Operation::WriteOpen:return "write-open";case Operation::Write:return "write";case Operation::Truncate:return "truncate";default:return "copy-write";}}
inline void report(int fd,std::string_view hint,const std::string& data,Operation op)noexcept{
 if(!enabled())return;
 const int saved_errno=errno;
 try{
  const Route route=opened(fd,hint,data);
  // Bounded per process, no paths, IDs, contents, fds, timestamps or hashes.
  static std::atomic<unsigned> events{0};
  if(route!=Route::Irrelevant&&events.fetch_add(1,std::memory_order_relaxed)<64)
   std::fprintf(stderr,"LLMP save-audit: operation=%s route=%s\n",name(op),name(route));
 }catch(...){/* diagnostics must never turn a game operation into failure */}
 errno=saved_errno;
}
}
