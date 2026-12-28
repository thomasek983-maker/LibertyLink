// SPDX-License-Identifier: GPL-3.0-only
// Synthetic non-blocking connect state machine; does NOT claim native AF_UNIX or Mac proof.
#include "../game-adapters/liberty-pro-max/llmp_community_preview.h"
#include <cassert>
#include <cstdio>
int main(){
 using llmp_community::preview_connect_bounded;
 int calls=0,probes=0;bool stop=false;
 auto stopping=[&]{return stop;};auto verify=[&]{++probes;return true;};
 auto ready=[&]{++calls;return 1;};
 assert(preview_connect_bounded([]{return 0;},ready,verify,stopping));assert(calls==0&&probes==1);
 assert(preview_connect_bounded([]{return 1;},[&]{return ++calls==3?1:0;},verify,stopping));assert(calls==3&&probes==2);
 assert(!preview_connect_bounded([]{return -1;},ready,verify,stopping));assert(probes==2);
 assert(!preview_connect_bounded([]{return 1;},[]{return -1;},verify,stopping));assert(probes==2);
 assert(!preview_connect_bounded([]{return 0;},ready,[]{return false;},stopping));
 stop=true;assert(!preview_connect_bounded([]{assert(false);return 0;},ready,verify,stopping));
 stop=false;calls=0;assert(!preview_connect_bounded([]{return 1;},[&]{stop=++calls==4;return 0;},verify,stopping));assert(calls==4&&probes==2);
 stop=false;assert(!preview_connect_bounded([]{return 0;},ready,[&]{stop=true;return true;},stopping));
 std::puts("Community preview connect synthetic: success, retry, error, peer rejection, cancel, deadline and final cancel PASS");
}
