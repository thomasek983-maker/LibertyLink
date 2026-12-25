#pragma once
// SPDX-License-Identifier: GPL-3.0-only
// Shared keyboard-driven game menu. Native draw adapters own string lifetimes.
#include "llmp_native_net.h"
#include <string>
#include <vector>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <utility>
namespace llmp_native {
// Display-only translation. Protocol strings and launcher commands remain unchanged.
inline bool czech_ui(){
 static const bool cs=[]{
#ifdef _WIN32
  if(const char* dir=std::getenv("LOCALAPPDATA")){
   std::ifstream f(std::filesystem::path(dir)/"LibertyLink"/"ui-language.txt");
   std::string code;if(f>>code)return code=="cs";
  }
#endif
  const char* code=std::getenv("LLMP_UI_LANGUAGE");
  return code&&std::string(code)=="cs";
 }();
 return cs;
}
inline std::string ui_text(const std::string& s){
 if(!czech_ui())return s;
 const auto footer=s.find("   Enter pick   Backspace back   F4 close");
 if(footer!=std::string::npos)return s.substr(0,footer)+"   Enter vyber   Backspace zpet   F4 zavrit";
 static const std::pair<const char*,const char*> labels[]={
  {"PLAYER","HRAC"},{"WANTED LEVEL","HLEDANOST"},{"SPAWN VEHICLE","VYTVORIT VOZIDLO"},
  {"MY VEHICLE","MOJE VOZIDLO"},{"WEAPONS","ZBRANE"},{"WORLD","SVET"},
  {"Keep the desktop launcher running","Nech spusteny launcher"},
  {"Previous launcher request still pending","Predchozi pozadavek stale ceka"},
  {"Cannot contact launcher","Launcher neodpovida"},
  {"Request sent to launcher","Pozadavek odeslan"},
  {"CONNECTED","PRIPOJENO"},
  {"CONNECTING","PRIPOJOVANI"},
  {"Reconnect","Pripojit znovu"},
  {"Join configured server","Pripojit k serveru"},
  {"Server browser","Servery"},
  {"Find LAN sessions","Najit hry v LAN"},
  {"Host Game","Zalozit hru"},
  {"Open desktop launcher","Otevrit launcher"},
  {"Players","Hraci"},
  {"Session roster","Seznam hracu"},
  {"Friends","Pratele"},
  {"Share your session address","Sdilet adresu hry"},
  {"Settings","Nastaveni"},
  {"Crossplay options","Hra mezi platformami"},
  {"Disconnect","Odpojit"},
  {"Leave multiplayer","Opustit hru vice hracu"},
  {"Stop hosting","Ukoncit hostovani"},
  {"Stop your local relay","Zastavit mistni server"},
  {"Close menu","Zavrit menu"},
  {"Trainer","Trainer"},
  {"Offline practice only","Pouze offline trenink"},
  {"LOCAL TRAINER","MISTNI TRAINER"},
  {"Heal and armour","Uzdravit a doplnit vestu"},
  {"Clear wanted level","Zrusit hledanost"},
  {"Repair current car","Opravit aktualni vozidlo"},
  {"Set noon","Nastavit poledne"},
  {"Set midnight","Nastavit pulnoc"},
  {"Sunny weather","Slunecno"},
  {"Restore normal weather","Obnovit normalni pocasi"},
  {"Disconnect first","Nejdrive se odpoj"},
  {"Trainer disabled during missions","Trainer je behem misi vypnuty"},
  {"Trainer action unavailable","Funkce traineru neni dostupna"},
  {"No current vehicle","Nejsi ve vozidle"},
  {"Trainer action applied locally","Funkce traineru provedena mistne"},
  {"Acts only on your local game","Pouze ve tve mistni hre"},
  {"Return to game","Zpet do hry"},
  {"SCANNING LOCAL NETWORK","HLEDANI V MISTNI SITI"},
  {"LAN / VIRTUAL LAN","LAN / VIRTUALNI LAN"},
  {"Refresh","Obnovit"},
  {"Search local broadcast and configured IP","Prohledat LAN a nastavenou IP"},
  {"Direct connection","Prime pripojeni"},
  {" ms discovery"," ms odezva"},
  {"Back","Zpet"},
  {"Main menu","Hlavni menu"},
  {"LIVE SESSION","PROBIHA HRA"},
  {"NOT CONNECTED","NEPRIPOJENO"},
  {"You","Ty"},
  {"Local player","Mistni hrac"},
  {"Passenger","Spolujezdec"},
  {"Driving","Ridic"},
  {"On foot","Pesky"},
  {"SESSION SETTINGS","NASTAVENI HRY"},
  {"Vehicle replication","Synchronizace vozidel"},
  {"Enabled","Zapnuto"},
  {"Disabled","Vypnuto"},
  {"Voice chat","Hlasovy chat"},
  {"Not available in this build","V teto verzi nedostupne"},
  {"INVITE VIA LAN","POZVAT PRES LAN"},
  {"Server address","Adresa serveru"},
  {"Copy invite address","Kopirovat pozvanku"},
  {"Copy current IP and port via launcher","Kopirovat IP a port pres launcher"},
  {"Network","Sit"},
  {"Same LAN or private virtual LAN","Stejna LAN nebo soukroma virtualni LAN"},
  {"Player","Hrac"},
  {"Wanted level","Hledanost"},
  {"Spawn vehicle","Vytvorit vozidlo"},
  {"My vehicle","Moje vozidlo"},
  {"Weapons","Zbrane"},
  {"World","Svet"},
  {"God mode","Nesmrtelnost"},
  {"Never wanted","Bez hledanosti"},
  {"Never tired","Bez unavy"},
  {"Heal + full armour","Uzdravit a doplnit vestu"},
  {"Add $100,000","Pridat $100,000"},
  {"Add $1,000,000","Pridat $1,000,000"},
  {"Teleport to map marker","Presun na znacku mapy"},
  {"Max it (6 stars)","Maximum (6 hvezd)"},
  {"Clear","Zrusit"},
  {"Fix + clean","Opravit a umyt"},
  {"Indestructible","Neznicitelne"},
  {"Boost!","Zrychlit!"},
  {"Flip upright","Otocit na kola"},
  {"Random colour","Nahodna barva"},
  {"Explode it","Odpalit"},
  {"Give ALL weapons","Vsechny zbrane"},
  {"Slow motion","Zpomaleny cas"},
  {"Empty streets","Prazdne ulice"},
  {"Everyone runs from you","Vsichni utikaji"},
  {"Moon gravity","Mesicni gravitace"},
  {"Fly through windscreen","Pruletem pres sklo"},
  {"Launch me into the sky","Vystrelit do nebe"},
  {"Explosion in front","Vyber explozi pred hracem"},
  {"6 stars + god mode","6 hvezd a nesmrtelnost"},
  {"Disconnect before changing vehicle settings","Pred zmenou vozidel se odpoj"},
  {"LIBERTYLINK  /  MULTIPLAYER","LIBERTYLINK  /  HRA V SITI"},
  {"UP/DOWN  Select    ENTER  Confirm    F10  Close","NAHORU/DOLU  Vyber    ENTER  Potvrdit    F10  Zavrit"},
  {"On","Zap"},
  {"Off","Vyp"},
  {"Weather","Pocasi"},
  {"Time","Cas"},
 };
 for(auto entry:labels)if(s==entry.first)return entry.second;
 if(s.rfind("Player ",0)==0)return "Hrac "+s.substr(7);
 if(s.rfind("Players ",0)==0)return "Hraci "+s.substr(8);
 if(s.size()>=13&&s.compare(s.size()-13,13," ms discovery")==0)return s.substr(0,s.size()-13)+" ms odezva";
 return s;
}
// Separate key edge state, so the F10 menu cannot consume legacy F4 trainer input.
struct MenuKeyEdges {
 std::array<bool,256> down_{};
 bool pressed(int key,bool down){if(key<0||key>=int(down_.size()))return false;const bool hit=down&&!down_[key];down_[key]=down;return hit;}
};
inline bool multiplayer_menu_open=false;
struct Endpoint {
 std::string ip; unsigned port=27890; unsigned count=0; int ping=-1;
 std::string label()const{return ip+":"+std::to_string(port);}
 bool same(const Endpoint& b)const{return ip==b.ip&&port==b.port;}
};
inline bool parse_discovery(const uint8_t* b,size_t n,const std::array<uint8_t,24>& q,uint32_t source,int ms,Endpoint& e){
 if(n!=32||std::memcmp(b,"LLN3HERE",8)||std::memcmp(b+8,q.data()+8,16)||!local(source))return false;
 uint32_t a=uint32_t(b[24])<<24|uint32_t(b[25])<<16|uint32_t(b[26])<<8|uint32_t(b[27]);
 unsigned port=unsigned(b[28])<<8|unsigned(b[29]);
 if(!local(a)||(a>>24==127&&source>>24!=127)||port<1024||b[31]!=4||b[30]>4)return false;
 char ip[16]{};std::snprintf(ip,sizeof ip,"%u.%u.%u.%u",unsigned(b[24]),unsigned(b[25]),unsigned(b[26]),unsigned(b[27]));
 e={ip,port,b[30],ms};return true;
}
class Browser {
 Socket fd=invalid;
#ifdef _WIN32
 bool winsock=false;
#endif
 std::array<uint8_t,24> query{};
 Clock::time_point started{};
 public:
 std::vector<Endpoint> results;
 Browser()=default;Browser(const Browser&)=delete;Browser& operator=(const Browser&)=delete;
 ~Browser(){stop();
#ifdef _WIN32
 if(winsock)WSACleanup();
#endif
 }
 void stop(){if(fd!=invalid){close_socket(fd);fd=invalid;}}
 bool scanning()const{return fd!=invalid;}
 void start(const Endpoint& target){
  stop();results.clear();
#ifdef _WIN32
  if(!winsock){WSADATA w{};if(WSAStartup(MAKEWORD(2,2),&w))return;winsock=true;}
#endif
  fd=socket(AF_INET,SOCK_DGRAM,IPPROTO_UDP);if(fd==invalid)return;
  int yes=1;
  if(!nonblocking(fd)||setsockopt(fd,SOL_SOCKET,SO_BROADCAST,reinterpret_cast<const char*>(&yes),sizeof yes)!=0){stop();return;}
  std::memcpy(query.data(),"LLN3FIND",8);
  try{std::random_device r;for(size_t i=8;i<query.size();++i)query[i]=uint8_t(r());}catch(...){stop();return;}
  started=Clock::now();
  auto send_query=[&](const char* ip){
   sockaddr_in a{};a.sin_family=AF_INET;a.sin_port=htons(27891);
   if(inet_pton(AF_INET,ip,&a.sin_addr)==1)
    (void)sendto(fd,reinterpret_cast<const char*>(query.data()),int(query.size()),0,reinterpret_cast<sockaddr*>(&a),sizeof a);
  };
  send_query("255.255.255.255");send_query("127.0.0.1");
  sockaddr_in a{};if(inet_pton(AF_INET,target.ip.c_str(),&a.sin_addr)==1&&local(ntohl(a.sin_addr.s_addr)))send_query(target.ip.c_str());
 }
 void poll(Clock::time_point now){
  if(fd==invalid)return;
  for(int i=0;i<16;++i){
   std::array<uint8_t,128> b{};sockaddr_in source{};
#ifdef _WIN32
   int len=sizeof source;
#else
   socklen_t len=sizeof source;
#endif
   auto n=recvfrom(fd,reinterpret_cast<char*>(b.data()),int(b.size()),0,reinterpret_cast<sockaddr*>(&source),&len);
   if(n<0)break;
   Endpoint e;
   if(!parse_discovery(b.data(),size_t(n),query,ntohl(source.sin_addr.s_addr),int(std::chrono::duration_cast<std::chrono::milliseconds>(now-started).count()),e))continue;
   if(results.size()>=24)continue;
   if(std::none_of(results.begin(),results.end(),[&](const Endpoint& a){return a.same(e);}))results.push_back(e);
  }
  if(now-started>=std::chrono::milliseconds(1400))stop();
 }
};
enum class TrainerAction { None, Heal, ClearWanted, RepairCar, Noon, Midnight, Sunny, ReleaseWeather };
class Menu {
 enum Page {Home,Servers,Players,Settings,Friends,Trainer};
 Page page=Home;
 size_t cursor=0;
 bool initialized=false,shown=false;
 bool active_=false,vehicles_=false;
 TrainerAction trainer_pending_=TrainerAction::None;
 Endpoint target_,host_endpoint_;
 std::filesystem::path request_path_;
 std::string token_,notice_;
 Browser browser;
 bool request(const char* action,const std::string& value=""){
  if(request_path_.empty()||token_.size()!=32){notice_="Keep the desktop launcher running";return false;}
  std::error_code ec;
  if(std::filesystem::exists(request_path_,ec)||ec){notice_="Previous launcher request still pending";return false;}
  auto tmp=request_path_;tmp+=".tmp";
  {std::ofstream f(tmp,std::ios::binary|std::ios::trunc);f<<token_<<'\n'<<action<<'\n'<<value<<'\n';if(!f){notice_="Cannot contact launcher";return false;}}
  std::filesystem::rename(tmp,request_path_,ec);
  if(ec){std::filesystem::remove(tmp,ec);notice_="Cannot contact launcher";return false;}
  notice_="Request sent to launcher";return true;
 }
 struct Row{std::string title,detail;int action;};
 enum {Join=1,Scan,PlayerList,Options,Invite,Leave,Close,Back,ToggleCars,Host,StopHost,CopyInvite,OpenTrainer,TrainerHeal,TrainerWanted,TrainerRepair,TrainerNoon,TrainerMidnight,TrainerSunny,TrainerWeatherNormal,Choose=100};
 public:
 void init(std::string host,unsigned port,bool cars){if(initialized)return;initialized=true;target_={std::move(host),port?port:27890,0,-1};vehicles_=cars;}
 void controls(std::string host,unsigned port,std::filesystem::path path,std::string token){
  if(!request_path_.empty()||path.empty()||token.size()!=32)return;
  sockaddr_in a{};if(inet_pton(AF_INET,host.c_str(),&a.sin_addr)!=1||!local(ntohl(a.sin_addr.s_addr))||port<1024||port>65535)return;
  if(!std::all_of(token.begin(),token.end(),[](char c){return (c>='0'&&c<='9')||(c>='a'&&c<='f')||(c>='A'&&c<='F');}))return;
  host_endpoint_={std::move(host),port,0,-1};request_path_=std::move(path);token_=std::move(token);
 }
 void join_configured(Client& client){client.disconnect();active_=true;shown=false;browser.stop();}
 bool open()const{return shown;}
 bool active()const{return active_;}
 bool vehicles()const{return vehicles_;}
 TrainerAction take_trainer_action(){auto pending=trainer_pending_;trainer_pending_=TrainerAction::None;return pending;}
 void trainer_notice(const std::string& value){notice_=value;}
 const Endpoint& target()const{return target_;}
 void toggle(){shown=!shown;page=Home;cursor=0;if(!shown)browser.stop();}
 // Key is a rising-edge predicate for virtual-key codes; Rect/Text use normalized screen coordinates.
 template<class Key,class Rect,class Text>
 void frame(Client& client,Clock::time_point now,Key key,Rect rect,Text render){
  auto text=[&](float x,float y,const std::string& label,float scale,unsigned r,unsigned g,unsigned b){
   render(x,y,ui_text(label),scale,r,g,b);
  };
  const bool toggle_key=key(0x79),up=key(0x26),down=key(0x28),enter=key(0x0d),back=key(0x08);
  if(toggle_key)toggle();
  if(!shown)return;
  browser.poll(now);
  if(back){if(page==Home)toggle();else{page=Home;cursor=0;}return;}
  const bool connected=client.connected(now);
  std::vector<Row> rows;
  std::string subtitle;
  if(page==Home){
   subtitle=connected?"CONNECTED":active_?"CONNECTING":"OFFLINE";
   rows={{active_?"Reconnect":"Join configured server",target_.label(),Join},{"Server browser","Find LAN sessions",Scan},{"Host Game",request_path_.empty()?"Open desktop launcher":host_endpoint_.label(),Host},{"Players","Session roster",PlayerList},{"Friends","Share your session address",Invite},{"Settings","Crossplay options",Options},{"Disconnect","Leave multiplayer",Leave},{"Stop hosting","Stop your local relay",StopHost},{"Trainer","Offline practice only",OpenTrainer},{"Close menu","Return to game",Close}};
  }else if(page==Servers){
   subtitle=browser.scanning()?"SCANNING LOCAL NETWORK":"LAN / VIRTUAL LAN";
   rows.push_back({"Refresh","Search local broadcast and configured IP",Scan});
   rows.push_back({"Direct connection",target_.label(),Join});
   for(size_t i=0;i<browser.results.size();++i){auto& e=browser.results[i];rows.push_back({e.label(),std::to_string(e.count)+"/4   "+std::to_string(e.ping)+" ms discovery",Choose+int(i)});}
   rows.push_back({"Back","Main menu",Back});
  }else if(page==Players){
   subtitle=connected?"LIVE SESSION":"NOT CONNECTED";
   if(connected){rows.push_back({"You","Local player",0});for(const auto& p:client.peers)if(p.id&&now-p.seen<std::chrono::seconds(3)){char id[24]{};std::snprintf(id,sizeof id,"Player %08X",unsigned(p.id&0xffffffffu));rows.push_back({id,p.goal.car?(p.goal.seat?"Passenger":"Driving"):"On foot",0});}}
   rows.push_back({"Back","Main menu",Back});
  }else if(page==Settings){
   subtitle="SESSION SETTINGS";
   rows={{"Vehicle replication",vehicles_?"Enabled":"Disabled",ToggleCars},{"Voice chat","Not available in this build",0},{"Back","Main menu",Back}};
  }else if(page==Trainer){
   subtitle="LOCAL TRAINER";
   rows={{"Heal and armour","Acts only on your local game",TrainerHeal},{"Clear wanted level","Acts only on your local game",TrainerWanted},{"Repair current car","Acts only on your local game",TrainerRepair},{"Set noon","Acts only on your local game",TrainerNoon},{"Set midnight","Acts only on your local game",TrainerMidnight},{"Sunny weather","Acts only on your local game",TrainerSunny},{"Restore normal weather","Acts only on your local game",TrainerWeatherNormal},{"Back","Main menu",Back}};
  }else{
   subtitle="INVITE VIA LAN";
   rows={{"Server address",target_.label(),0},{"Copy invite address","Copy current IP and port via launcher",CopyInvite},{"Network","Same LAN or private virtual LAN",0},{"Back","Main menu",Back}};
  }
  if(rows.empty())return;
  cursor=std::min(cursor,rows.size()-1);
  if(up)cursor=(cursor+rows.size()-1)%rows.size();
  if(down)cursor=(cursor+1)%rows.size();
  if(enter){
   int a=rows[cursor].action;
   if(a==Close){shown=false;browser.stop();return;}
   if(a==Back){page=Home;cursor=0;return;}
   if(a==Scan){page=Servers;cursor=0;browser.start(target_);return;}
   if(a==PlayerList){page=Players;cursor=0;return;}
   if(a==Options){page=Settings;cursor=0;return;}
   if(a==Invite){page=Friends;cursor=0;return;}
   if(a==OpenTrainer){page=Trainer;cursor=0;return;}
   if(a>=TrainerHeal&&a<=TrainerWeatherNormal){
    if(active_){notice_="Disconnect first";trainer_pending_=TrainerAction::None;return;}
    trainer_pending_=static_cast<TrainerAction>(a-TrainerHeal+1);return;
   }
   if(a==Leave){active_=false;client.disconnect();page=Home;cursor=0;return;}
   if(a==Host){if(request("host")){target_=host_endpoint_;a=Join;}else return;}
   if(a==StopHost){if(request("stop")){if(target_.same(host_endpoint_)){active_=false;client.disconnect();}}return;}
   if(a==CopyInvite){request("copy",target_.label());return;}
   if(a==ToggleCars){if(!active_)vehicles_=!vehicles_;else notice_="Disconnect before changing vehicle settings";return;}
   if(a>=Choose&&size_t(a-Choose)<browser.results.size()){target_=browser.results[size_t(a-Choose)];a=Join;}
   if(a==Join){client.disconnect();active_=true;shown=false;browser.stop();return;}
  }
  constexpr size_t visible=8;
  const size_t first=cursor>=visible?cursor-visible+1:0;
  rect(.035f,.09f,.39f,.54f,22,23,25,246);
  rect(.035f,.09f,.39f,.075f,36,38,41,255);
  rect(.035f,.09f,.004f,.075f,250,189,64,255);
  text(.052f,.10f,"LIBERTYLINK  /  MULTIPLAYER",.49f,245,249,255);
  text(.052f,.143f,subtitle,.29f,220,239,250);
  const std::string ping=connected&&client.ping_ms()>=0?std::to_string(client.ping_ms())+" ms":"--";
  unsigned count=connected?1u:0u;if(connected)for(const auto& p:client.peers)if(p.id&&now-p.seen<std::chrono::seconds(3))++count;
  text(.052f,.177f,"Players "+std::to_string(count)+"/4    RTT "+ping,.32f,250,189,64);
  for(size_t i=first;i<rows.size()&&i<first+visible;++i){
   float y=.214f+float(i-first)*.041f;
   if(i==cursor)rect(.045f,y-.002f,.37f,.039f,80,58,24,255);
   text(.054f,y,rows[i].title,.34f,245,248,255);
   text(.054f,y+.019f,rows[i].detail,.25f,223,222,215);
  }
  text(.052f,.556f,"UP/DOWN  Select    ENTER  Confirm    F10  Close",.26f,216,218,218);
  if(!notice_.empty())text(.052f,.589f,notice_,.26f,250,189,64);
 }
};
}
