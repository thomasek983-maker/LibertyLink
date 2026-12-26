// SPDX-License-Identifier: GPL-3.0-only
// No-game child: exact native Mac language helpers, no sockets or engine calls.
#include "llmp_minigames.h"
#include <cassert>
#include <cstdlib>
#include <iostream>
#include <string_view>
using namespace llmp_native;
int main(int argc,char** argv) {
 assert(argc==2);const std::string expected=argv[1];assert(expected=="cs"||expected=="en");
 const auto* passed=std::getenv("LLMP_UI_LANGUAGE");assert(passed&&expected==passed);
 const bool cs=expected=="cs";assert(czech_ui()==cs);
 auto equal=[&](const std::string& got,const char* en,const char* cz) {
  assert(got==(cs?cz:en));for(unsigned char c:got)assert(c>=32&&c<=126);
 };
 // Exact production labels used by F3, F4, F10 and hosted Events.
 equal(mini_access_label(MiniAccess::Ready),"LOCAL FREE ROAM","VOLNA HRA OFFLINE");
 equal(ui_text("Heal and armour"),"Heal and armour","Uzdravit a doplnit vestu");
 equal(ui_text("LOCAL CHEATS / F4"),"LOCAL CHEATS / F4","MISTNI CHEATY / F4");
 equal(ui_text("Offline free roam only"),"Offline free roam only","Pouze offline mimo mise");
 equal(ui_text("Host Game"),"Host Game","Zalozit hru");
 equal(ui_text("SERVER BROWSER"),"SERVER BROWSER","SERVERY");
 equal(EventsPhone::title(0),"Session setup","Nastaveni relace");
 equal(EventsPhone::title(1),"Cops & Robbers","Policajti a lupici");
 equal(EventsPhone::title(5),"Taxi & cargo jobs","Taxi a nakladni zakazky");
 MissionResult result;result.status=1;
 const auto banner=mission_result_label(result,czech_ui());
 assert(banner.rfind(cs?"Host nahlasil splneni mise: ":"Host registered mission passed: ",0)==0);
 for(unsigned char c:banner)assert(c>=32&&c<=126);
 std::cout<<"Native F3/F4/F10/Events language "<<expected<<" and ASCII labels PASS\n";
}
