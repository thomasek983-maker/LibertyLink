#include "../game-adapters/liberty-pro-max/llmp_draw_guard.h"
#include <cassert>
#include <cstring>
#include <array>
using namespace llmp_draw_guard;
int main(){
 unsigned checked=0;
 auto both=[&](uint64_t p){++checked;return p==0x10000||p==0x11000;};
 assert(substitute(true,return_site,0x10f00,0,record_size,0x20000,both)&&checked==2);
 auto first=[](uint64_t p){return p==0x10000;};
 assert(!substitute(true,return_site,0x10f00,0,record_size,0x20000,first));
 assert(substitute(true,return_site,0x10000,0,record_size,0x20000,first));
 assert(!substitute(true,return_site,0,0,record_size,0x20000,both));
 assert(!substitute(true,return_site,0x10000,0x11000,record_size,0x20000,both));
 assert(!substitute(true,return_site+1,0x10000,0,record_size,0x20000,both));
 assert(!substitute(false,return_site,0x10000,0,record_size,0x20000,both));
 assert(!substitute(true,return_site,0x10000,0,record_size-1,0x20000,both));
 assert(!substitute(true,return_site,0x10000,0,record_size,0x10020,both));
 assert(!substitute(true,return_site,0xffffff00u,0,record_size,0x200000000ull,[](uint64_t){return true;}));
}
