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
  {"Host mission active","Host je v misi"},{"Host free roam","Host mimo misi"},{"Host story unavailable","Stav pribehu neznamy"},{"Host story","Pribeh hostitele"},{"Observed status only","Pouze stav"},{"Observed mission script","Pozorovany skript mise"},{"Script unknown / ambiguous","Skript neznamy / nejednoznacny"},{"Host mission presentation","Prezentace mise hostitele"},{"Presentation playing (observed)","Prezentace probiha (pozorovani)"},{"Presentation idle (observed)","Prezentace neprobiha (pozorovani)"},
  {"OVERVIEW","PREHLED"},{"SERVER BROWSER","SERVERY"},{"PLAYERS","HRACI"},{"SETTINGS","NASTAVENI"},{"INVITES","POZVANKY"},
  {"SESSION ONLINE","HRA ONLINE"},{"CONNECTING TO HOST","PRIPOJUJI K HOSTITELI"},{"LIVE SESSION","PROBIHA HRA"},{"Live session roster","Seznam hracu"},
  {"TRAINER HOME","HLAVNI MENU TRAINERU"},{"LOCKED IN CO-OP","ZAMKNUTO V CO-OP"},{"SINGLE PLAYER","HRA JEDNOHO HRACE"},{"CHAOS","CHAOS"},
  {"UP/DOWN  NAVIGATE    ENTER  SELECT    BACKSPACE  BACK","NAHORU/DOLU VYBER   ENTER POTVRDIT   BACKSPACE ZPET"},
  {"F10  MULTIPLAYER MENU   /   F4  TRAINER","F10 HRA V SITI  /  F4 TRAINER"},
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
  {"Zombie survival","Zombie rezim"},{"Local outdoor free roam only","Pouze venku mimo mise a LAN"},{"Zombie survival enabled","Zombie rezim zapnut"},{"Zombie survival disabled","Zombie rezim vypnut"},{"Defeated","Porazeno"},{"Avatar","Avatar"},{"Story character","Pribehova postava"},{"Appearance for other players","Vzhled pro ostatni hrace"},{"Use story character","Pouzit pribehovou postavu"},{"Selected","Vybrano"},{"Stop vehicle","Zastavit vozidlo"},{"Equip unarmed","Schovat zbran"},{"Set normal time","Obnovit rychlost casu"},{"Set noon","Nastavit poledne"},{"Set midnight","Nastavit pulnoc"},{"LOCAL CHEATS / F4","MISTNI CHEATY / F4"},{"LIBERTY CITY / MULTIPLAYER","LIBERTY CITY / HRA V SITI"},{"Avatar selected for peers","Avatar vybran pro spoluhrace"},{"Avatar changes are visual for peers","Avatar je vzhled pro spoluhrace"},{"Offline free roam only","Pouze offline mimo mise"},{"Player","Hrac"},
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
// GTA IV-inspired graphite HUD: common colors and geometry, native fonts, no external artwork.
struct HudTheme {
 static constexpr unsigned ink=12, panel=21, header=34, orange_r=232, orange_g=141, orange_b=58;
 static constexpr unsigned text_r=245,text_g=245,text_b=241;
 template<class Rect> static void panel_frame(Rect rect,float x,float y,float w,float h,float e){
  auto a=[&](float v){return unsigned(std::clamp(v*e,0.f,255.f));};
  rect(x-.004f,y-.004f,w+.008f,h+.008f,0,0,0,a(150));
  rect(x,y,w,h,panel,panel+2,panel+4,a(242));rect(x,y,w,.105f,header,header+2,header+4,a(255));
  rect(x+.012f,y+.112f,w-.024f,h-.122f,12,15,18,a(75));
  rect(x,y,w,.004f,orange_r,orange_g,orange_b,a(255));
  rect(x,y+.103f,w,.002f,94,94,94,a(210));
 }
 template<class Rect>static void selection(Rect rect,float x,float y,float w,float h,float e,float pulse){
  auto a=[&](float v){return unsigned(std::clamp(v*e,0.f,255.f));};
  rect(x,y,w,h,43,59,52,a(245));
  rect(x,y,.005f,h,orange_r,orange_g,orange_b,a(255));
  rect(x+.007f,y+h-.002f,(w-.007f)*(.18f+.13f*std::clamp(pulse,0.f,1.f)),.002f,orange_r,orange_g,orange_b,a(220));
 }
};
struct AvatarChoice {const char* label;const char* model;};
inline constexpr AvatarChoice avatar_choices[]={{"Story character",""},{"Roman Bellic","IG_ROMAN"},{"Little Jacob","IG_JACOB"},{"Brucie Kibbutz","IG_BRUCIE"},{"Packie McReary","IG_PACKIE"},{"Mallorie","IG_MALLORIE"},{"Police officer","M_Y_COP"}};
inline uint32_t avatar_hash(std::string_view value){
 uint32_t h=0;for(char ch:value){h+=uint8_t(ch>='A'&&ch<='Z'?ch+32:ch);h+=h<<10;h^=h>>6;}h+=h<<3;h^=h>>11;h+=h<<15;return h;
}
struct AvatarPreference {
 size_t selected=0;
 bool choose(size_t i){if(i>=std::size(avatar_choices))return false;selected=i;return true;}
 template<class Valid> uint32_t advertised(uint32_t actual,Valid valid)const{
  if(!selected||selected>=std::size(avatar_choices))return actual;
  const uint32_t h=avatar_hash(avatar_choices[selected].model);return h&&valid(h)?h:actual;
 }
};
inline AvatarPreference avatar_preference;
inline bool trainer_network_active=false;
inline uint16_t trainer_session_rights=0;
inline uint32_t trainer_local_vehicle=0;
// Separate key edge state, so the F10 menu cannot consume legacy F4 trainer input.
struct MenuKeyEdges {
 std::array<bool,256> down_{};
 bool pressed(int key,bool down){if(key<0||key>=int(down_.size()))return false;const bool hit=down&&!down_[key];down_[key]=down;return hit;}
};
// Poll keyboard edge state every gameplay frame, even when a menu is hidden.
// Prevent a held gameplay key from being misread as a fresh trainer action.
struct TrainerKeyFrame {
 std::array<bool,256> hit{};
 template<class Edge> void sample(Edge edge){
  hit.fill(false);
  for(int vk:{0x73,0x74,0x75,0x76,0x77,0x78,0x26,0x28,0x25,0x27,0x0d,0x08})hit[vk]=edge(vk);
 }
 bool pressed(int vk)const{return vk>=0&&vk<int(hit.size())&&hit[vk];}
};
inline bool multiplayer_menu_open=false;
struct Endpoint {
 std::string ip; unsigned port=27890; unsigned count=0; int ping=-1;
 std::string label()const{return ip+":"+std::to_string(port);}
 bool same(const Endpoint& b)const{return ip==b.ip&&port==b.port;}
 bool trusted()const{
  sockaddr_in a{};return inet_pton(AF_INET,ip.c_str(),&a.sin_addr)==1&&local(ntohl(a.sin_addr.s_addr))&&port>=1024&&port<=65535;
 }
};
inline bool parse_discovery(const uint8_t* b,size_t n,const std::array<uint8_t,24>& q,uint32_t source,int ms,Endpoint& e){
 if(n!=32||std::memcmp(b,"LLN3HERE",8)||std::memcmp(b+8,q.data()+8,16)||!local(source))return false;
 uint32_t a=uint32_t(b[24])<<24|uint32_t(b[25])<<16|uint32_t(b[26])<<8|uint32_t(b[27]);
 unsigned port=unsigned(b[28])<<8|unsigned(b[29]);
 if(!local(a)||(a>>24==127&&source>>24!=127)||port<1024||b[31]!=4||b[30]>4)return false;
 char ip[16]{};std::snprintf(ip,sizeof ip,"%u.%u.%u.%u",unsigned(b[24]),unsigned(b[25]),unsigned(b[26]),unsigned(b[27]));
 e={ip,port,b[30],ms};return true;
}
// Real game discovery is private LAN, while portable test fixtures select
// LoopbackOnly explicitly and never emit a broadcast or configured-IP packet.
enum class DiscoveryScope {Lan,LoopbackOnly};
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
 // Discovery is a snapshot, not an assurance of current availability.
 bool fresh(Clock::time_point now)const{return started!=Clock::time_point{}&&now>=started&&now-started<std::chrono::seconds(15);}
 void start(const Endpoint& target,DiscoveryScope scope=DiscoveryScope::Lan){
  stop();results.clear();started={};
#ifdef _WIN32
  if(!winsock){WSADATA w{};if(WSAStartup(MAKEWORD(2,2),&w))return;winsock=true;}
#endif
  fd=socket(AF_INET,SOCK_DGRAM,IPPROTO_UDP);if(fd==invalid)return;
  int yes=1;
  if(!nonblocking(fd)||(scope==DiscoveryScope::Lan&&setsockopt(fd,SOL_SOCKET,SO_BROADCAST,reinterpret_cast<const char*>(&yes),sizeof yes)!=0)){stop();return;}
  std::memcpy(query.data(),"LLN3FIND",8);
  try{std::random_device r;for(size_t i=8;i<query.size();++i)query[i]=uint8_t(r());}catch(...){stop();return;}
  started=Clock::now();
  auto send_query=[&](const char* ip){
   sockaddr_in a{};a.sin_family=AF_INET;a.sin_port=htons(27891);
   if(inet_pton(AF_INET,ip,&a.sin_addr)==1)
    (void)sendto(fd,reinterpret_cast<const char*>(query.data()),int(query.size()),0,reinterpret_cast<sockaddr*>(&a),sizeof a);
  };
  if(scope==DiscoveryScope::Lan)send_query("255.255.255.255");
  send_query("127.0.0.1");
  if(scope==DiscoveryScope::Lan&&target.ip!="127.0.0.1"&&target.trusted())send_query(target.ip.c_str());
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
inline constexpr bool menu_toggle_key(int vk) { return vk==0x79; } // F10; F4 belongs to the trainer
class Menu {
 enum Page {Home,Session,Settings,Players,Friends,HostSettings,PlayerPermissions,Chat,Social,KickConfirm};
 static bool top_level(Page p){return p==Home||p==Session||p==Settings;}
 static Page back_page(Page p){
  if(p==KickConfirm)return PlayerPermissions;
  if(p==PlayerPermissions)return HostSettings;
  if(p==Session||p==Settings)return Home;
  return Session;
 }
 static unsigned tab_index(Page p){return p==Home?0u:p==Settings?2u:1u;}
 // Optional write-status interface provided by the LAN authority layer. This
 // presentation never confuses a queued request with a confirmed grant.
 enum class WriteView {Idle,Pending,Confirmed,Unconfirmed};
 template<class C> static WriteView permission_write_view(C& client,Clock::time_point now){
  if constexpr(requires { client.acl_write_status(now); }){
   const auto state=client.acl_write_status(now);using S=decltype(client.acl_write_status(now));
   if(state==S::Pending)return WriteView::Pending;
   if(state==S::Confirmed)return WriteView::Confirmed;
   if(state==S::Unconfirmed)return WriteView::Unconfirmed;
  }
  return WriteView::Idle;
 }
 llmp_chat::Editor chat_editor_;
 uint64_t selected_acl_player_=0;uint64_t kick_target_=0;uint32_t kick_epoch_=0;
 Page page=Home;
 size_t cursor=0;
 bool initialized=false,shown=false;
 bool active_=false,vehicles_=false;
 float open_amount_=0.f;
 Clock::time_point last_frame_{};
 Endpoint target_,host_endpoint_,armed_server_;
 bool armed_server_valid_=false;
 std::filesystem::path request_path_;
 std::string token_,notice_;
 Browser browser;
 DiscoveryScope discovery_scope_=DiscoveryScope::Lan;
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
 struct Row{std::string title,detail;int action;uint64_t peer=0;uint32_t invitation=0;uint8_t code=0;};
 Row social_armed_{};
 enum {Join=1,Scan,PlayerList,Options,Invite,Leave,Close,Back,ToggleCars,Host,StopHost,CopyInvite,HostOptions,ACLDefaultHeal,ACLDefaultVehicle,ACLDefaultUnarmed,ACLPlayerHeal,ACLPlayerVehicle,ACLPlayerUnarmed,ACLPlayerInherit,ChatOpen,SocialOpen,SocialInvite,SocialRespond,SocialStats,KickOpen,KickNow,SessionOpen,Choose=100,ACLChoose=200};
 public:
 void init(std::string host,unsigned port,bool cars,DiscoveryScope scope=DiscoveryScope::Lan){if(initialized)return;initialized=true;target_={std::move(host),port?port:27890,0,-1};vehicles_=cars;discovery_scope_=scope;}
 void controls(std::string host,unsigned port,std::filesystem::path path,std::string token){
  if(!request_path_.empty()||path.empty()||token.size()!=32)return;
  sockaddr_in a{};if(inet_pton(AF_INET,host.c_str(),&a.sin_addr)!=1||!local(ntohl(a.sin_addr.s_addr))||port<1024||port>65535)return;
  if(!std::all_of(token.begin(),token.end(),[](char c){return (c>='0'&&c<='9')||(c>='a'&&c<='f')||(c>='A'&&c<='F');}))return;
  host_endpoint_={std::move(host),port,0,-1};request_path_=std::move(path);token_=std::move(token);
 }
 void join_configured(Client& client){client.disconnect();chat_editor_.clear();active_=true;shown=false;armed_server_valid_=false;browser.stop();}
 bool open()const{return shown;}
 bool active()const{return active_;}
 bool vehicles()const{return vehicles_;}
 const Endpoint& target()const{return target_;}
 // A native startup can show the menu programmatically; discovery must
 // only begin on an explicit F10 open or Refresh action.
 void toggle(bool discover_on_open=false){
  shown=!shown;page=Home;cursor=0;chat_editor_.clear();armed_server_valid_=false;
  if(shown){notice_.clear();if(discover_on_open)browser.start(target_,discovery_scope_);}else browser.stop();
 }
 // Key is a rising-edge predicate for virtual-key codes; Rect/Text use normalized screen coordinates.
 template<class Key,class Rect,class Text>
 void frame(Client& client,Clock::time_point now,Key key,Rect rect,Text render){
  auto text=[&](float x,float y,const std::string& value,float scale,unsigned r,unsigned g,unsigned b){render(x,y,ui_text(value),scale,r,g,b);};
  const bool kicked_now=active_&&client.was_kicked();
  if(kicked_now){active_=false;trainer_session_rights=0;client.disconnect();chat_editor_.clear();social_armed_={};kick_target_=0;page=Home;cursor=0;shown=true;armed_server_valid_=false;browser.stop();notice_=czech_ui()?"Hostitel te odebral. Zvol Rychle pripojeni.":"Removed by session host. Select Quick connect to rejoin.";}
  trainer_session_rights=active_?client.trainer_rights(now):0;
  const bool toggle_key=menu_toggle_key(0x79)&&key(0x79);
  const bool up_hit=key(0x26),down_hit=key(0x28),left_hit=key(0x25),right_hit=key(0x27),enter_hit=key(0x0d),back_hit=key(0x08);
  const bool up=shown&&!toggle_key&&up_hit,down=shown&&!toggle_key&&down_hit,
    enter=shown&&!toggle_key&&!kicked_now&&enter_hit,back=shown&&!toggle_key&&back_hit;
  if(toggle_key)toggle(true);

  float dt=.016f;
  if(last_frame_!=Clock::time_point{})dt=std::clamp(std::chrono::duration<float>(now-last_frame_).count(),0.f,.10f);
  last_frame_=now;
  const float target_open=shown?1.f:0.f;
  open_amount_+=(target_open-open_amount_)*(1.f-std::exp(-dt*14.f));
  if(!shown&&open_amount_<.004f){open_amount_=0.f;return;}
  if(shown)browser.poll(now);

  if(back&&page!=Chat){if(page==Home)toggle();else{page=back_page(page);cursor=0;armed_server_valid_=false;}}
  const bool tab_move=shown&&!toggle_key&&!back&&top_level(page)&&(left_hit!=right_hit);
  if(tab_move){
   const unsigned next=(tab_index(page)+(right_hit?1u:2u))%3u;
   page=next==0?Home:next==1?Session:Settings;
   cursor=0;notice_.clear();armed_server_valid_=false;
  }
  const bool connected=client.connected(now);
  // An active/pending LAN session is not a disposable browser selection.
  const bool session_held=active_||connected;
  const auto acl=client.host_permissions(now);
  const bool own_acl=connected&&acl.host&&acl.host==client.identity()&&acl.supported;
  const auto write_view=permission_write_view(client,now);
  const bool permission_locked=write_view==WriteView::Pending||write_view==WriteView::Unconfirmed;
  if(own_acl&&kick_target_&&client.kick_confirmed(kick_target_,now)){notice_=czech_ui()?"Server odebral hrace":"Player removed by server";kick_target_=0;}
  if(own_acl&&kick_target_&&client.kick_unconfirmed(kick_target_,now)){notice_=czech_ui()?"Odebrani nepotvrzeno; vysledek neznamy":"No removal confirmation; outcome unknown";kick_target_=0;}
  const auto label=[](const char* en,const char* cs){return czech_ui()?std::string(cs):std::string(en);};
  if(page==Chat){
   // Chat input is an explicit character palette in the existing F10 modal
   // menu (arrows/Enter/backspace only). It never captures movement/letter
   // keys or auto-sends a draft when the user opens a menu.
   chat_editor_.observe(connected?client.identity():0);
   const bool chat_live=connected&&client.chat_ready(now);
   if(shown&&!toggle_key){
    if(!connected&&back){chat_editor_.clear();page=Session;cursor=0;notice_.clear();return;}
    if(connected){
     const auto action=chat_editor_.input(up,down,left_hit,right_hit,enter,back);
     if(action==llmp_chat::EditorAction::Close){page=Session;cursor=0;notice_.clear();return;}
     if(action==llmp_chat::EditorAction::Send){
      if(chat_live&&client.send_chat(chat_editor_.draft,now)){chat_editor_.sent();notice_=label("Sent to relay (UDP may lose messages)","Odeslano serveru (UDP bez zaruky)");}
      else notice_=label("Not sent; wait and retry","Neodeslano; pockej a zkus znovu");
     }
    }
   }
   const float e=std::clamp(open_amount_,0.f,1.f);
   const float x=.052f-(1.f-e)*.06f,y=.055f+(1.f-e)*.015f,w=.82f,h=.88f;
   HudTheme::panel_frame(rect,x,y,w,h,e);
   if(!shown)return;
   text(x+.025f,y+.014f,"LIBERTYLINK",.43f,245,245,241);
   text(x+.025f,y+.060f,label("LAN CHAT","LAN CHAT"),.32f,250,189,64);
   text(x+.265f,y+.065f,chat_live?label("READY / LOCAL SESSION","PRIPRAVEN / MISTNI RELACE"):connected?label("Waiting for chat-compatible server","Cekam na kompatibilni chat server"):label("Join a LAN session first","Nejdrive se pripoj k LAN"),.24f,chat_live?100u:245u,chat_live?218u:179u,chat_live?150u:96u);
   rect(x+.022f,y+.105f,w-.044f,.19f,18,20,23,215);
   auto name=[&](const llmp_chat::Record& r){
    if(r.local)return label("You (sent)","Ty (odeslano)");
    auto nickname=client.peer_nickname(r.id);if(!nickname.empty())return nickname;
    char fallback[25]{};std::snprintf(fallback,sizeof fallback,czech_ui()?"Hrac #%04X":"Player #%04X",unsigned(r.id&0xffffu));return std::string(fallback);
   };
   const auto lines=llmp_chat::preview(client.chat_records(),now,chat_editor_.older,name);
   if(lines.empty())text(x+.04f,y+.128f,label("No messages yet","Zatim bez zprav"),.23f,171,174,177);
   // Chat data bypasses the static UI translation table and is sanitized
   // before its script HUD call. No network input ever enters Warn/Log/Say.
   for(size_t i=0;i<lines.size();++i)render(x+.04f,y+.118f+float(i)*.034f,lines[i],.24f,225,230,232);
   const auto display=llmp_chat::display(chat_editor_.draft);
   const size_t visible=56;
   const size_t start=display.size()>2*visible?display.size()-2*visible:0;
   text(x+.025f,y+.312f,label("DRAFT: ","ZPRAVA: ")+std::to_string(chat_editor_.draft.size())+"/256",.25f,250,189,64);
   render(x+.04f,y+.348f,(start?"...":"")+display.substr(start,visible),.27f,245,245,241);
   if(display.size()>start+visible)render(x+.04f,y+.380f,display.substr(start+visible),.27f,245,245,241);
   for(size_t r=0;r<llmp_chat::Editor::letters.size();++r)
    render(x+.04f,y+.435f+float(r)*.044f,chat_editor_.line(r),.28f,chat_editor_.row==r?250u:210u,chat_editor_.row==r?189u:208u,chat_editor_.row==r?64u:200u);
   render(x+.04f,y+.704f,chat_editor_.controls(czech_ui()),.24f,chat_editor_.row==llmp_chat::Editor::letters.size()?250u:210u,chat_editor_.row==llmp_chat::Editor::letters.size()?189u:208u,chat_editor_.row==llmp_chat::Editor::letters.size()?64u:200u);
   if(!notice_.empty())text(x+.025f,y+.747f,notice_,.23f,244,190,106);
   text(x+.025f,y+.788f,label("ARROWS + ENTER: CHOOSE CHARACTER  /  BACKSPACE: DELETE","SIPKY + ENTER: VYBER ZNAKU  /  BACKSPACE: SMAZE"),.21f,195,192,185);
   text(x+.025f,y+.822f,label("SEND CELL SENDS  /  ASCII INPUT  /  F10 CLOSE","ODESLAT POSLE ZPRAVU  /  ASCII ZNAKY  /  F10 ZAVRIT"),.21f,232,141,58);
   return;
  }
  const auto state_label=[&](uint16_t rights,uint16_t bit){return rights&bit?label("Allowed","Povoleno"):label("Blocked","Zakazano");};
  const auto acl_name=[&](uint64_t id){
   auto name=id==client.identity()?label("You / host","Ty / hostitel"):client.peer_nickname(id);
   char number[24]{};std::snprintf(number,sizeof number," #%04X",unsigned(id&0xffffu));
   return (name.empty()?label("Player","Hrac"):name)+number;
  };
  const ACLRow* selected_acl=nullptr;for(size_t i=0;i<acl.count;++i)if(acl.rows[i].id==selected_acl_player_)selected_acl=&acl.rows[i];
  std::vector<Row> rows;
  std::string subtitle;
  if(page==Home){
   subtitle=browser.scanning()?label("Finding LAN sessions...","Hledam mistni relace..."):
    browser.fresh(now)?label("LAN discovery results (last scan)","Vysledky posledniho hledani LAN"):
    label("Refresh to find nearby LAN sessions","Obnov pro vyhledani mistnich her");
   const bool target_ok=target_.trusted(),launcher_ok=!request_path_.empty();
   if(session_held)rows.push_back({connected?label("Current LAN session","Aktualni LAN relace"):label("Connection in progress","Probiha pripojovani"),
    target_.label()+label("  /  Open session controls","  /  Otevrit ovladani relace"),SessionOpen});
   else rows.push_back({label("Quick connect","Rychle pripojeni"),
    target_ok?target_.label():label("Choose a private LAN address in the launcher","Vyber soukromou adresu v launcheru"),target_ok?Join:0});
   rows.push_back({label("Refresh LAN servers","Obnovit LAN servery"),
    browser.scanning()?label("Waiting for discovery replies","Cekam na odpovedi serveru"):label("Scan LAN and configured address","Prohledat LAN a nastavenou adresu"),browser.scanning()?0:Scan});
   rows.push_back({label("Host LAN game","Zalozit LAN hru"),
    session_held?label("Disconnect before hosting","Pred hostovanim se odpoj"):launcher_ok?host_endpoint_.label():label("Open desktop launcher first","Nejdrive otevri launcher"),!session_held&&launcher_ok?Host:0});
   if(browser.fresh(now)){
    for(size_t i=0;i<browser.results.size();++i){
     const auto& endpoint=browser.results[i];
     const bool full=endpoint.count>=4, current=session_held&&endpoint.same(target_);
     const std::string suffix=current?label("   CURRENT","   AKTUALNI"):session_held?
       label("   DISCONNECT FIRST","   NEJDRIV SE ODPOJ"):full?label("   FULL","   PLNO"):"";
     rows.push_back({endpoint.label(),std::to_string(endpoint.count)+"/4   "+std::to_string(endpoint.ping)+
       label(" ms discovery"," ms odezva hledani")+suffix,current?SessionOpen:session_held||full?0:Choose+int(i)});
    }
   }
   if(!browser.scanning()&&(!browser.fresh(now)||browser.results.empty()))
    rows.push_back({label("No current LAN results","Zadne aktualni LAN vysledky"),session_held?label("Refresh or open current session","Obnov nebo otevri aktualni relaci"):label("Refresh or use Quick connect","Obnov nebo pouzij rychle pripojeni"),0});
  }else if(page==Session){
   if(connected){
    const auto host_story=client.story(now);
    subtitle=(own_acl?label("Host","Hostitel"):acl.supported&&acl.host?label("Guest","Host"):label("Role unknown","Role nezname"))+
     " / "+(host_story.id?(host_story.active?label("Host mission active","Hostitel v misi"):label("Host free roam","Hostitel mimo misi")):label("Host activity unknown","Aktivita hostitele neznama"));
   }else subtitle=session_held?label("Connection in progress / cancel below","Probiha pripojovani / lze zrusit nize"):label("Join a LAN session first","Nejdrive se pripoj k LAN");
   rows={{label("Players","Hraci"),connected?label("Players seen in this session","Hraci videni v teto relaci"):label("Not connected","Nepripojeno"),connected?PlayerList:0},
    {label("Permissions","Opravneni"),!connected?label("Not connected","Nepripojeno"):own_acl?label("Host settings / manage player access","Nastaveni hostitele / pristup hracu"):acl.supported?label("View your trainer access","Zobrazit pristup k traineru"):label("Waiting for compatible server","Cekam na kompatibilni server"),connected?HostOptions:0},
    {label("LAN chat","LAN chat"),connected?label("Text messages in your session","Textove zpravy v relaci"):label("Not connected","Nepripojeno"),connected?ChatOpen:0},
    {label("Invites and statistics","Pozvanky a statistiky"),connected?label("Session invitations and server counters","Pozvanky a udaje serveru"):label("Not connected","Nepripojeno"),connected?SocialOpen:0},
    {label("Share server address","Sdilet adresu serveru"),target_.trusted()?target_.label():label("No configured address","Zadna nastavena adresa"),target_.trusted()?Invite:0},
    {session_held&&!connected?label("Cancel connection","Zrusit pripojovani"):label("Disconnect","Odpojit"),session_held?label("Leave or cancel the current session","Opustit nebo zrusit relaci"):label("Not connected","Nepripojeno"),session_held?Leave:0},
    {label("Stop local hosting","Ukoncit mistni hostovani"),request_path_.empty()?label("Open desktop launcher first","Nejdrive otevri launcher"):label("Ask launcher to stop its local relay","Pozadat launcher o zastaveni serveru"),request_path_.empty()?0:StopHost}};
  }else if(page==Players){
   subtitle=connected?"LIVE SESSION":"NOT CONNECTED";
   if(connected){rows.push_back({"You",client.nickname().empty()?"Local player":client.nickname(),0});for(const auto& p:client.peers)if(p.id&&now-p.seen<std::chrono::seconds(3)){char id[24]{};std::snprintf(id,sizeof id,"Player %04X",unsigned(p.id&0xffffu));auto nickname=client.peer_nickname(p.id);rows.push_back({nickname.empty()?std::string(id):nickname,p.goal.car?(p.goal.seat?"Passenger":"Driving"):"On foot",0});}}
   if(connected){const auto story=client.story(now);rows.push_back({"Host story",story.id?(story.active?"Host mission active":"Host free roam"):"Host story unavailable",0});if(story.active){const auto label=mission_script_label(client.observed_host_mission(now));rows.push_back({"Observed mission script",label.empty()?"Script unknown / ambiguous":std::string(label),0});}const auto cue=client.observed_host_mission_cue(now);if(cue)rows.push_back({"Host mission presentation",cue==2?"Presentation playing (observed)":"Presentation idle (observed)",0});}
   rows.push_back({"Back",label("Session","Relace"),Back});
  }else if(page==HostSettings){
   subtitle=own_acl?label("HOST / LAN PERMISSIONS","HOSTITEL / OPRAVNENI LAN"):label("YOUR TRAINER PERMISSIONS","TVA OPRAVNENI TRAINERU");
   if(!acl.supported)rows.push_back({label("Waiting for compatible server","Cekam na kompatibilni server"),label("Trainer locked until permission arrives","Trainer zamcen do potvrzeni"),0});
   else if(own_acl){
    rows.push_back({label("Default: heal + armour","Vychozi: zivot a vesta"),state_label(acl.default_rights,aclHeal),permission_locked?0:ACLDefaultHeal});
    rows.push_back({label("Default: repair own car","Vychozi: oprava vlastniho auta"),state_label(acl.default_rights,aclVehicle),permission_locked?0:ACLDefaultVehicle});
    rows.push_back({label("Default: equip unarmed","Vychozi: schovat zbran"),state_label(acl.default_rights,aclUnarmed),permission_locked?0:ACLDefaultUnarmed});
    for(size_t i=0;i<acl.count;++i){const auto& r=acl.rows[i];rows.push_back({acl_name(r.id),r.override_set?label("Individual permissions","Vlastni opravneni"):label("Inherits default","Dedi vychozi"),ACLChoose+int(i)});}
   }else{
    rows.push_back({label("Heal + armour","Zivot a vesta"),state_label(acl.rights,aclHeal),0});
    rows.push_back({label("Repair own car","Oprava vlastniho auta"),state_label(acl.rights,aclVehicle),0});
    rows.push_back({label("Equip unarmed","Schovat zbran"),state_label(acl.rights,aclUnarmed),0});
   }
   if(acl.suspended&&acl.supported)rows.push_back({label("Permissions suspended","Opravneni pozastavena"),label("Mission or race in progress","Probiha mise nebo zavod"),0});
   rows.push_back({"Back",label("Session","Relace"),Back});
  }else if(page==PlayerPermissions){
   subtitle=selected_acl?acl_name(selected_acl->id):label("Player left","Hrac se odpojil");
   if(own_acl&&selected_acl){
    rows={{label("Heal + armour","Zivot a vesta"),state_label(selected_acl->configured,aclHeal),permission_locked?0:ACLPlayerHeal},{label("Repair own car","Oprava vlastniho auta"),state_label(selected_acl->configured,aclVehicle),permission_locked?0:ACLPlayerVehicle},{label("Equip unarmed","Schovat zbran"),state_label(selected_acl->configured,aclUnarmed),permission_locked?0:ACLPlayerUnarmed},{label("Inherit server default","Dedit vychozi server"),selected_acl->override_set?label("Individual override","Vlastni nastaveni"):label("Already inherited","Jiz dedi"),(permission_locked||!selected_acl->override_set)?0:ACLPlayerInherit}};
   }
   if(own_acl&&selected_acl&&selected_acl->id!=client.identity())rows.push_back({label("Remove player from LAN session","Odebrat hrace z LAN relace"),label("Requires confirmation; not a ban","Vyzaduje potvrzeni; nejde o ban"),KickOpen});
   rows.push_back({"Back",label("Host settings","Nastaveni serveru"),Back});
  }else if(page==Social){
   subtitle=client.chat_ready(now)?label("SESSION INVITES / EXPLICIT CHOICE","POZVANKY / VLASTNI VOLBA"):label("Waiting for compatible server","Cekam na kompatibilni server");
   auto social_name=[&](uint64_t id){auto n=llmp_chat::display(client.peer_nickname(id));return n.empty()?std::to_string(id):n;};
   auto activity_name=[&](uint8_t type){return type==1?label("Party","Skupina"):type==2?label("Race","Zavod"):label("Time Trial spectator","Divak casovky");};
   if(client.chat_ready(now)){
    rows.push_back({label("Refresh my session stats","Obnovit moje statistiky"),label("Server-confirmed counters only","Pouze udaje serveru"),SocialStats});
    const auto& stats=client.social().stats();if(stats.ready&&stats.found){rows.push_back({label("Time / messages","Cas / zpravy"),std::to_string(stats.counts[0])+"s  /  "+std::to_string(stats.counts[1])+" / "+std::to_string(stats.counts[2]),0});rows.push_back({label("Invites sent / received","Pozvanky odeslane / prijate"),std::to_string(stats.counts[3])+" / "+std::to_string(stats.counts[4]),0});rows.push_back({label("Accepted / declined / expired","Prijato / odmitnuto / vyprselo"),std::to_string(stats.counts[5])+" / "+std::to_string(stats.counts[6])+" / "+std::to_string(stats.counts[7]),0});}
    for(auto it=client.social().invites().rbegin();it!=client.social().invites().rend();++it){const auto& inv=*it;using S=llmp_social::State;
     std::string desc=activity_name(inv.activity)+" / "+social_name(inv.other);
     if(inv.incoming&&inv.state==S::Pending){rows.push_back({label("Accept invitation","Prijmout pozvanku"),desc,SocialRespond,inv.other,inv.id,1});rows.push_back({label("Decline invitation","Odmitnout pozvanku"),desc,SocialRespond,inv.other,inv.id,2});}
     else {auto status=inv.state==S::Sent?label("Sent, awaiting server","Odeslano, cekam na server"):inv.state==S::Pending?label("Pending reply","Ceka na odpoved"):inv.state==S::Responding?label("Response sent","Odpoved odeslana"):inv.state==S::Accepted?label("Accepted (no automatic join)","Prijato (bez auto pripojeni)"):inv.state==S::Declined?label("Declined","Odmitnuto"):inv.state==S::Expired?label("Expired","Vyprselo"):inv.state==S::Rejected?label("Rejected","Zamitnuto"):label("Outcome unknown","Vysledek neznamy");rows.push_back({status,desc,0});}
    }
    for(const auto& peer:client.peers)if(peer.id&&client.social_live_peer(peer.id,now))for(uint8_t kind=1;kind<=3;++kind)rows.push_back({label("Invite: ","Pozvat: ")+activity_name(kind),social_name(peer.id),SocialInvite,peer.id,0,kind});
   }
   rows.push_back({"Back",label("Session","Relace"),Back});
  }else if(page==KickConfirm){
   subtitle=label("CONFIRM SESSION REMOVAL","POTVRDIT ODEBRANI Z RELACE");
   rows.push_back({label("Cancel","Zrusit"),label("Keep this player in the session","Ponechat hrace v relaci"),Back});
   if(own_acl&&selected_acl&&selected_acl->id==kick_target_&&client.story(now).epoch==kick_epoch_&&kick_target_!=client.identity())rows.push_back({label("Remove from current session","Odebrat z aktualni relace"),acl_name(kick_target_),KickNow});
  }else if(page==Settings){
   subtitle="SESSION SETTINGS";
   rows={{"Vehicle replication",session_held?label("Disconnect before changing settings","Pred zmenou se odpoj"):vehicles_?"Enabled":"Disabled",session_held?0:ToggleCars},
    {"Voice chat","Not available in this build",0},
    {label("Network diagnostics","Diagnostika site"),label("Use the desktop launcher for network checks","Kontrolu site spust v launcheru"),0},
    {label("Community multiplayer","Komunitni hra"),label("Not available in this client","V tomto klientu nedostupne"),0}};
  }else{
   subtitle="INVITE VIA LAN";
   rows={{"Server address",target_.label(),0},{"Copy invite address",request_path_.empty()?label("Open desktop launcher first","Nejdrive otevri launcher"):"Copy current IP and port via launcher",request_path_.empty()?0:CopyInvite},{"Network","Same LAN or private virtual LAN",0},{"Back",label("Session","Relace"),Back}};
  }
  if(rows.empty())return;
  cursor=std::min(cursor,rows.size()-1);
  if(shown&&!tab_move&&!back&&up)cursor=(cursor+rows.size()-1)%rows.size();
  if(shown&&!tab_move&&!back&&down)cursor=(cursor+1)%rows.size();
  const Page presented_page=page;const size_t presented_cursor=cursor;
  // Navigation plus Enter in one sampled frame is selection only. This
  // avoids accidentally leaving a session (or sending an ACL/host request).
  if(shown&&enter&&!tab_move&&!back&&!up&&!down&&!left_hit&&!right_hit){
   int a=rows[cursor].action;
   if(a==Close){shown=false;browser.stop();}
   else if(a==Back){page=back_page(page);cursor=0;armed_server_valid_=false;}
   else if(a==Scan){cursor=0;armed_server_valid_=false;notice_.clear();browser.start(target_,discovery_scope_);}
   else if(a==SessionOpen){page=Session;cursor=0;notice_.clear();armed_server_valid_=false;}
   else if(a==PlayerList){page=Players;cursor=0;}
   else if(a==Options){page=Settings;cursor=0;}
   else if(a==HostOptions){page=HostSettings;cursor=0;}
   else if(a==SocialOpen){page=Social;cursor=0;social_armed_={};notice_.clear();}
   else if(a==SocialStats||a==SocialInvite||a==SocialRespond){
    const auto& row=rows[cursor];const bool same=social_armed_.action==a&&social_armed_.peer==row.peer&&social_armed_.invitation==row.invitation&&social_armed_.code==row.code;
    if(!same||up||down)notice_=label("Selection changed; press Enter again","Vyber zmenen; stiskni Enter znovu");
    else{bool ok=a==SocialStats?client.social_stats(now):a==SocialInvite?client.social_invite(row.peer,row.code,now):client.social_respond(row.peer,row.invitation,row.code,now);notice_=ok?label("Request sent (not confirmed)","Zadost odeslana (nepotvrzena)"):label("Not sent; refresh or wait","Neodeslano; obnov nebo pockej");}
   }
   else if(a==ChatOpen){page=Chat;cursor=0;chat_editor_.clear();notice_.clear();}
   else if(a==KickOpen){if(own_acl&&selected_acl&&selected_acl->id!=client.identity()){kick_target_=selected_acl->id;kick_epoch_=client.story(now).epoch;page=KickConfirm;cursor=0;}}
   else if(a==KickNow){if(!up&&!down&&own_acl&&selected_acl&&selected_acl->id==kick_target_&&client.send_kick(kick_target_,kick_epoch_,now)){notice_=label("Removal requested; awaiting relay","Odebrani vyzadano; cekam na server");page=HostSettings;cursor=0;}else notice_=label("Player or host changed; cancelled","Hrac nebo hostitel se zmenil; zruseno");}
   else if(a>=ACLChoose&&a<ACLChoose+4){if(own_acl&&size_t(a-ACLChoose)<acl.count){selected_acl_player_=acl.rows[size_t(a-ACLChoose)].id;page=PlayerPermissions;cursor=0;}}
   else if(a>=ACLDefaultHeal&&a<=ACLDefaultUnarmed){
    const uint16_t bit=uint16_t(1u<<(a-ACLDefaultHeal));
    if(own_acl&&client.send_acl(ACLCommand::SetDefault,now,acl.default_rights^bit))notice_=label("Permission request sent","Zmena opravneni odeslana");
    else notice_=label("Wait for server, then retry","Pockej na server a zkus znovu");
   }
   else if(a>=ACLPlayerHeal&&a<=ACLPlayerInherit){
    const bool inherit=a==ACLPlayerInherit;
    const uint16_t bit=inherit?0:uint16_t(1u<<(a-ACLPlayerHeal));
    if(own_acl&&selected_acl&&client.send_acl(inherit?ACLCommand::ClearPlayer:ACLCommand::SetPlayer,now,inherit?0:selected_acl->configured^bit,selected_acl->id))notice_=label("Permission request sent","Zmena opravneni odeslana");
    else notice_=label("Wait for server, then retry","Pockej na server a zkus znovu");
   }
   else if(a==Invite){page=Friends;cursor=0;}
   else if(a==Leave){active_=false;trainer_session_rights=0;client.disconnect();page=Home;cursor=0;armed_server_valid_=false;notice_=label("Disconnected","Odpojeno");}
   else if(a==Host){if(!session_held&&request("host")){target_=host_endpoint_;a=Join;}else a=0;}
   else if(a==StopHost){if(request("stop")&&target_.same(host_endpoint_)){active_=false;client.disconnect();}}
   else if(a==CopyInvite){request("copy",target_.label());}
   else if(a==ToggleCars){if(!session_held)vehicles_=!vehicles_;else notice_="Disconnect before changing vehicle settings";}
   else if(a>=Choose&&size_t(a-Choose)<browser.results.size()){
    // A reply can arrive in the same frame as Enter while the formerly
    // selected row was empty. Only act on a previously rendered endpoint.
    const auto& endpoint=browser.results[size_t(a-Choose)];
    if(!session_held&&armed_server_valid_&&armed_server_.same(endpoint)&&browser.fresh(now)&&endpoint.trusted()&&endpoint.count<4){
     target_=endpoint;a=Join;
    }else notice_=label("Server selection changed; press Enter again","Vyber serveru se zmenil; stiskni Enter znovu");
   }
   if(a==Join&&!session_held){trainer_session_rights=0;client.disconnect();active_=true;shown=false;browser.stop();armed_server_valid_=false;}
  }

  if(page==presented_page&&page==Social&&cursor<rows.size())social_armed_=rows[cursor];else social_armed_={};
  armed_server_valid_=shown&&page==presented_page&&page==Home&&rows[cursor].action>=Choose&&
    size_t(rows[cursor].action-Choose)<browser.results.size();
  if(armed_server_valid_)armed_server_=browser.results[size_t(rows[cursor].action-Choose)];
  const float e=std::clamp(open_amount_,0.f,1.f);
  // CitizenIV-inspired server-first shell: graphite cards, amber focus,
  // real local session status, three stable tabs. Native GTA text has no
  // alpha, so hide it immediately on close and animate only the background.
  const float x=.12f,y=.067f+(1.f-e)*.018f,w=.76f,h=.86f;
  const auto alpha=[&](float value){return unsigned(std::clamp(value*e,0.f,255.f));};
  rect(x-.008f,y-.008f,w+.016f,h+.016f,0,0,0,alpha(150));
  rect(x,y,w,h,18,21,24,alpha(248));
  rect(x,y,w,.006f,250,189,64,alpha(255));
  if(!shown)return;
  text(x+.027f,y+.023f,"LIBERTYLINK",.49f,245,245,241);
  text(x+.029f,y+.078f,label("PRIVATE LAN / COMMUNITY LOCKED","SOUKROMA LAN / KOMUNITNI HRA ZAMCENA"),.23f,167,174,181);
  const std::string status=connected?label("CONNECTED","PRIPOJENO"):active_?label("WAITING FOR RELAY","CEKAM NA SERVER"):label("NOT CONNECTED","NEPRIPOJENO");
  const unsigned sr=connected?88u:active_?242u:154u,sg=connected?216u:active_?181u:169u,sb=connected?157u:active_?82u:184u;
  rect(x+.488f,y+.035f,.011f,.013f,sr,sg,sb,alpha(255));
  text(x+.508f,y+.028f,status,.25f,sr,sg,sb);
  unsigned count=connected?1u:0u;
  if(connected)for(const auto& peer:client.peers)if(peer.id&&now>=peer.seen&&now-peer.seen<std::chrono::seconds(3))++count;
  const std::string stats=label("Players seen: ","Videno hracu: ")+(connected?std::to_string(count):"--")+
   "   RTT "+(connected&&client.ping_ms()>=0?std::to_string(client.ping_ms())+" ms":"--");
  text(x+.488f,y+.076f,stats,.22f,180,185,190);

  const std::array<std::string,3> tabs={label("SERVERS","SERVERY"),label("SESSION","RELACE"),label("SETTINGS","NASTAVENI")};
  constexpr float tab_width=.228f;
  for(unsigned i=0;i<tabs.size();++i){
   const float tx=x+.028f+float(i)*(tab_width+.010f);
   const bool current=i==tab_index(presented_page);
   rect(tx,y+.123f,tab_width,.050f,current?43u:27u,current?40u:30u,current?29u:34u,alpha(255));
   if(current)rect(tx,y+.169f,tab_width,.004f,250,189,64,alpha(255));
   text(tx+.017f,y+.135f,tabs[i],.28f,current?250u:171u,current?189u:178u,current?64u:182u);
  }
  const auto page_name=presented_page==Home?label("LAN SERVER BROWSER","MISTNI SERVERY"):presented_page==Session?label("SESSION CONTROLS","OVLADANI RELACE"):presented_page==Players?label("PLAYERS","HRACI"):presented_page==Settings?label("SETTINGS","NASTAVENI"):presented_page==Social?label("SOCIAL","SPOLECENSTVI"):presented_page==HostSettings||presented_page==PlayerPermissions||presented_page==KickConfirm?label("PERMISSIONS","OPRAVNENI"):label("INVITES","POZVANKY");
  text(x+.030f,y+.193f,page_name,.30f,250,189,64);
  text(x+.030f,y+.228f,subtitle,.23f,177,181,185);
  constexpr size_t visible=7;
  const size_t first=presented_cursor>=visible?presented_cursor-visible+1:0;
  const float row_top=y+.268f,row_height=.063f;
  for(size_t i=first;i<rows.size()&&i<first+visible;++i){
   const float ry=row_top+float(i-first)*row_height;
   const bool selected=i==presented_cursor,actionable=rows[i].action!=0;
   rect(x+.025f,ry,w-.050f,.057f,selected?44u:27u,selected?41u:31u,selected?31u:36u,alpha(245));
   if(selected)rect(x+.025f,ry,.005f,.057f,250,189,64,alpha(255));
   text(x+.040f,ry+.005f,rows[i].title,.315f,actionable?245u:181u,actionable?245u:187u,actionable?239u:191u);
   text(x+.040f,ry+.030f,rows[i].detail,.23f,selected?235u:158u,selected?215u:168u,selected?167u:177u);
   if(selected)text(x+w-.105f,ry+.015f,actionable?label("ENTER","ENTER"):label("INFO","INFO"),.22f,actionable?250u:148u,actionable?189u:155u,actionable?64u:163u);
  }
  std::string shown_notice=notice_;
  if(presented_page==HostSettings||presented_page==PlayerPermissions){
   if(write_view==WriteView::Pending)shown_notice=label("Permission request sent","Zmena opravneni odeslana");
   else if(write_view==WriteView::Confirmed)shown_notice=label("Permission confirmed by server","Opravneni potvrzeno serverem");
   else if(write_view==WriteView::Unconfirmed)shown_notice=label("Permission unconfirmed; reconnect to edit","Opravneni nepotvrzeno; pripoj se znovu");
  }
  if(!shown_notice.empty())text(x+.030f,y+.720f,shown_notice,.23f,244,190,106);
  if(write_view==WriteView::Pending&&(presented_page==HostSettings||presented_page==PlayerPermissions))
   text(x+.410f,y+.720f,label("Awaiting server confirmation","Cekam na potvrzeni serveru"),.23f,181,187,191);
  rect(x+.028f,y+.758f,w-.056f,.002f,73,75,77,alpha(200));
  text(x+.030f,y+.773f,top_level(presented_page)?label("LEFT/RIGHT  TABS   UP/DOWN  SELECT   ENTER  OPEN","VLEVO/VPRAVO ZALOZKY   NAHORU/DOLU VYBER   ENTER OTEVRIT"):label("UP/DOWN  SELECT   ENTER  OPEN   BACKSPACE  BACK","NAHORU/DOLU VYBER   ENTER OTEVRIT   BACKSPACE ZPET"),.21f,185,190,195);
  text(x+.030f,y+.813f,label("F10 CLOSE   F3 ACTIVITIES   F4 TRAINER (ACCESS RULES APPLY)","F10 ZAVRIT   F3 AKTIVITY   F4 TRAINER (DLE OPRAVNENI)"),.21f,250,189,64);
  text(x+w-.080f,y+.773f,std::to_string(presented_cursor+1)+"/"+std::to_string(rows.size()),.21f,180,185,190);

 }
};
}
