#include "../game-adapters/liberty-pro-max/llmp_save_path_audit.h"
#include <cassert>
#include <filesystem>
#include <iostream>
using namespace llmp_save_audit;
int main(){
 assert(slot_name("SGTA400")&&slot_name("sgta414")&&!slot_name("SGTA415")&&!slot_name("SGTA4xx"));
 assert(guest_shape("/tmp/guest-sessions/01234567-89ab-cdef-0123-456789abcdef")&&!guest_shape("/tmp/guest-sessions/fake"));
 std::array<char,40> tmp{};std::strcpy(tmp.data(),"/tmp/llmp-save-audit-XXXXXX");
 assert(mkdtemp(tmp.data()));const std::filesystem::path root(tmp.data());
 struct Cleanup{std::filesystem::path p;~Cleanup(){std::error_code e;std::filesystem::remove_all(p,e);}} cleanup{root};
 auto host=root/"normal"/"gtaiv";
 auto xdg=root/"guest-sessions"/"01234567-89ab-cdef-0123-456789abcdef";
 auto guest=xdg/"gtaiv";
 auto slot=[](auto data){return data/std::string(relative_profile)/"SGTA400";};
 for(auto data:{host,guest})std::filesystem::create_directories(slot(data).parent_path());
 auto make=[](const auto& p){int fd=open(p.c_str(),O_RDWR|O_CREAT|O_EXCL,0600);assert(fd>=0&&write(fd,"x",1)==1);return fd;};
 int hf=make(slot(host));int gf=make(slot(guest));
 // The only bytes written are disposable synthetic fixture slots.
 setenv("LLMP_SAVE_AUDIT","1",1);setenv("GTAIV_SAVE_SYNC","0",1);
 unsetenv("XDG_DATA_HOME");
 assert(opened(hf,"SGTA400",host.string())==Route::LocalProfile);
 setenv("XDG_DATA_HOME",xdg.c_str(),1);
 assert(opened(gf,"SGTA400",guest.string())==Route::IsolatedShape);
 assert(opened(hf,"SGTA400",guest.string())==Route::OutsideExpected);
 assert(opened(gf,"SGTA401",guest.string())==Route::OutsideExpected);
 auto alias=root/"guest-hardlink";assert(link(slot(guest).c_str(),alias.c_str())==0);
 assert(opened(gf,"SGTA400",guest.string())==Route::Unverified);
 assert(unlink(alias.c_str())==0);
 setenv("GTAIV_SAVE_SYNC","1",1);assert(opened(gf,"SGTA400",guest.string())==Route::Unverified);
 setenv("GTAIV_SAVE_SYNC","0",1);
 report(gf,{},guest.string(),Operation::Write);
 report(hf,{},guest.string(),Operation::Write);
 unsetenv("LLMP_SAVE_AUDIT");assert(opened(gf,"SGTA400",guest.string())==Route::Irrelevant);
 close(hf);close(gf);std::cout<<"Synthetic host/guest actual FD route, foreign fd, slot mismatch, hardlink and cloud opt-out checks passed\n";
}
