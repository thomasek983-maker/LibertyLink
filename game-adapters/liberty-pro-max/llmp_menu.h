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
// Says what is really shared right now, from this game's own readback.
inline std::string shared_world_detail(const SharedWorldStatus& w,bool connected,Clock::time_point now,bool cs){
 char t[96]{};
 if(!w.enabled)return cs?"VYPNUTO v launcheru":"OFF in the launcher";
 if(!connected||w.at==Clock::time_point{}||now<w.at||now-w.at>std::chrono::seconds(3))return cs?"Ceka na hru a relaci":"Waiting for the game and a session";
 // Previous completed frame, not presence/current authority in this frame.
 if(w.previous_frame){auto prior=w;prior.previous_frame=false;return std::string(cs?"Minuly snimek: ":"Last frame: ")+shared_world_detail(prior,connected,now,cs);}
 if(w.host){
  if(!w.confirmed)std::snprintf(t,sizeof t,cs?"HOSTITEL / nepotvrzeno (%s)":"HOST / not confirmed (%s)",w.cut);
  else std::snprintf(t,sizeof t,cs?"HOSTITEL / relay OK, %u lidi, %u aut":"HOST / relay ack, %u peds, %u cars",w.sent_peds,w.sent_cars);
 }else if(!w.guest)return cs?"Hostitel zatim neznamy":"Host not known yet";
 else if(!w.confirmed)return cs?"HOST / svet hostitele zatim neprisel":"GUEST / no host world received yet";
 else if(!w.current_cut)return cs?"HOST / drzeny rez, aktualni neoveren":"GUEST / held cut, current unverified";
 else std::snprintf(t,sizeof t,cs?"HOST / overeno %u/%u%s; hustota %s":"GUEST / readback %u/%u%s; density %s",w.shown,w.offered,(w.omitted||w.shown<w.offered)?(cs?" cast":" partial"):"",w.thinned?(cs?"pozadavek":"request"):(cs?"bez poz.":"no req"));
 return t;
}
// Display-only translation. Protocol strings and launcher commands remain unchanged.
// Local diagnostic only, never a save-isolation or full-story capability claim.
inline const char* guest_guard_status_detail(GuestGuardStatus status,bool cs){
 switch(status){
  case GuestGuardStatus::Disabled:return cs?"Volitelna ochrana vypnuta":"Opt-in guard disabled";
  case GuestGuardStatus::Idle:return cs?"Mimo relaci":"Session inactive";
  case GuestGuardStatus::HooksUnconfirmed:return cs?"Nativni hooky nepotvrzeny":"Native hooks unconfirmed";
  case GuestGuardStatus::AwaitingAuthority:return cs?"Cekam na stav hostitele":"Awaiting host authority";
  case GuestGuardStatus::LocalHost:return cs?"Hostitel / host neoveren":"Local host / guest unverified";
  case GuestGuardStatus::Conflict:return cs?"Konflikt vlastniho pribehu":"Independent story conflict";
  case GuestGuardStatus::GuestGateReady:return cs?"Ochrana aktivni / savy neovereny":"Gate ready / saves unverified";
 }
 return cs?"Stav neoveren":"Status unverified";
}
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
  {"Zombie survival","Zombie rezim"},{"Local outdoor free roam only","Pouze venku mimo mise a LAN"},{"Zombie survival enabled","Zombie rezim zapnut"},{"Zombie survival disabled","Zombie rezim vypnut"},{"Defeated","Porazeno"},{"Avatar","Avatar"},{"Local swap readiness (read only)","Overeni lokalniho vzhledu (jen cteni)"},{"No local model mutation","Bez zmeny lokalni postavy"},{"Story character","Pribehova postava"},{"Appearance for other players","Vzhled pro ostatni hrace"},{"Use story character","Pouzit pribehovou postavu"},{"Selected","Vybrano"},{"Stop vehicle","Zastavit vozidlo"},{"Equip unarmed","Schovat zbran"},{"Set normal time","Obnovit rychlost casu"},{"Set noon","Nastavit poledne"},{"Set midnight","Nastavit pulnoc"},{"LOCAL CHEATS / F4","MISTNI CHEATY / F4"},{"LIBERTY CITY / MULTIPLAYER","LIBERTY CITY / HRA V SITI"},{"Avatar selected for peers","Avatar vybran pro spoluhrace"},{"Avatar changes are visual for peers","Avatar je vzhled pro spoluhrace"},{"Offline free roam only","Pouze offline mimo mise"},{"Player","Hrac"},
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
  {"Wash vehicle (offline)","Umyt vozidlo (offline)"},
  {"Dirty vehicle (offline)","Zaspinit vozidlo (offline)"},
  {"Visual only; own driven vehicle","Pouze vzhled; vlastni rizene vozidlo"},
  {"Primary paint + (offline)","Primarni barva + (offline)"},
  {"Primary paint - (offline)","Primarni barva - (offline)"},
  {"Secondary paint + (offline)","Sekundarni barva + (offline)"},
  {"Secondary paint - (offline)","Sekundarni barva - (offline)"},
  {"Change one paint slot","Zmenit jednu barvu"},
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
  {"Health, armour and character options","Zdravi, vesta a vlastnosti postavy"},
  {"Police attention and stars","Pozornost policie a hvezdy"},
  {"Cars, bikes, emergency and aircraft","Auta, motorky, zachranari a letadla"},
  {"Repair, boost and protection","Opravy, zrychleni a ochrana"},
  {"Give individual weapons or the full set","Jednotlive zbrane nebo cela sada"},
  {"Equip weapons","Vybavit zbrane"},
  {"Time, weather and traffic","Cas, pocasi a doprava"},
  {"Time, weather and effects","Cas, pocasi a efekty"},
  {"Gravity, pedestrians and explosions","Gravitace, chodci a vybuchy"},
  {"Offline only","Pouze offline"},
  {"Restore health and armour","Obnovit zdravi a vestu"},
  {"Increase story cash","Pridat penize v pribehu"},
  {"Use the waypoint on the map","Pouzit znacku na mape"},
  {"Trainer home","Hlavni menu traineru"},
  {"Maximum wanted","Maximum hledanosti"},{"Set six stars","Nastavit sest hvezd"},
  {"Clear wanted","Zrusit hledanost"},{"Remove all stars","Odebrat vsechny hvezdy"},
  {"Spawn and enter","Vytvorit a nastoupit"},{"Repair current vehicle","Opravit aktualni vozidlo"},
  {"Not in a vehicle","Nejsi ve vozidle"},{"Boost","Zrychlit"},{"Add forward speed","Pridat rychlost vpred"},
  {"Put the vehicle on its wheels","Otocit vozidlo na kola"},{"Change primary and secondary paint","Zmenit hlavni a vedlejsi barvu"},
  {"Set vehicle speed to zero","Zastavit vozidlo"},{"Destroy current vehicle","Znicit aktualni vozidlo"},
  {"Full weapon set and ammunition","Cela sada zbrani a naboje"},{"Keep inventory, put weapon away","Zachovat inventar a schovat zbran"},
  {"On foot only","Pouze pesky"},{"Create an explosion","Vytvorit vybuch"},{"Maximum wanted and invincibility","Maximum hledanosti a nesmrtelnost"},
  {"ON","ZAP"},{"OFF","VYP"},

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
// F10 uses its own wide native composition. No extra renderer/font/texture
// hook: draw calls use exactly the existing normalized rectangles and text.
enum class F10RowTone {Plain,Available,Current,Full,Locked,Empty};
struct F10Presentation {
 bool shown=false,home=false,top_level=false,scanning=false,held=false,connected=false;
 unsigned tab=0;
 size_t selected=0;
 float openness=0.f;
 std::string title,subtitle,status,stats,notice,secondary_notice,selected_verb;
};
struct F10Layout {
 static constexpr float left=.085f,width=.83f,height=.88f;
 static constexpr size_t home_visible=4,list_visible=7;
 // Windows has a 40-string HUD bank. Keep the full menu below it, and
 // reserve space for the native gameplay HUD drawn afterward.
 static constexpr size_t text_budget=36;
 static std::string label(const char* en,const char* cs){return czech_ui()?cs:en;}
 struct Fit {std::string value;float scale;};
 static float estimate(std::string_view value,float scale){
  // Deliberately conservative normalized width budget, not a GTA font
  // measurement. The fixture uses the same bound; live font QA still needed.
  float units=0;
  for(unsigned char c:value){
   if((c&0xc0)==0x80)continue; // never split UTF-8 continuation bytes
   units+=c==' '?0.45f:c=='i'||c=='l'||c=='I'||c=='.'||c==':'?0.50f:c=='M'||c=='W'||c=='@'?1.f:.76f;
  }
  return units*scale*.036f;
 }
 static Fit fit(std::string value,float scale,float allowed,float minimum=.18f){
  for(char& c:value)if(static_cast<unsigned char>(c)<32)c=' ';
  const float measured=estimate(value,scale);
  if(measured>allowed&&measured>0)scale=std::max(std::min(minimum,scale),scale*allowed/measured);
  if(value.size()<=124&&estimate(value,scale)<=allowed)return {std::move(value),scale};
  // Retain whole UTF-8 code points and leave room for the ellipsis.
  if(value.size()>121){
   size_t end=121;
   while(end&&((static_cast<unsigned char>(value[end])&0xc0)==0x80))--end;
   value.resize(end);
  }
  while(!value.empty()&&estimate(value+"...",scale)>allowed){
   size_t end=value.size()-1;
   while(end&&((static_cast<unsigned char>(value[end])&0xc0)==0x80))--end;
   value.resize(end);
  }
  if(estimate(value+"...",scale)<=allowed)value+="...";
  else value.clear();
  return {std::move(value),scale};
 }
 template<class Rows,class Rect,class Text>
 static void draw(const F10Presentation& p,const Rows& rows,Rect rect,Text render){
  const float e=std::clamp(p.openness,0.f,1.f);
  const float x=left,y=.055f+(1-e)*.014f,w=width,h=height;
  const auto alpha=[&](float a){return unsigned(std::clamp(a*e,0.f,255.f));};
  size_t strings=0;
  auto text=[&](float px,float py,const std::string& value,float scale,float allowed,unsigned r=229,unsigned g=234,unsigned b=232,bool literal=false){
   if(strings>=text_budget)return;
   auto clipped=fit(literal?value:ui_text(value),scale,allowed);
   if(!clipped.value.empty()){render(px,py,clipped.value,clipped.scale,r,g,b);++strings;}
  };
  rect(x-.008f,y-.008f,w+.016f,h+.016f,0,0,0,alpha(158));
  rect(x,y,w,h,17,21,24,alpha(250));
  rect(x,y,w,.005f,250,189,64,alpha(255));
  if(!p.shown)return;
  text(x+.026f,y+.024f,"LIBERTYLINK",.49f,.42f,245,245,241);
  text(x+.027f,y+.078f,label("PRIVATE LAN / COMMUNITY LOCKED","SOUKROMA LAN / KOMUNITNI HRA ZAMCENA"),.23f,.45f,168,181,185);

  unsigned sr=p.connected?88u:p.held?242u:154u,sg=p.connected?216u:p.held?181u:169u,sb=p.connected?157u:p.held?82u:184u;
  rect(x+.524f,y+.020f,.284f,.086f,27,34,38,alpha(255));
  rect(x+.537f,y+.034f,.008f,.013f,sr,sg,sb,alpha(255));
  text(x+.552f,y+.028f,p.status,.27f,.245f,sr,sg,sb);
  text(x+.537f,y+.073f,p.stats,.235f,.259f,175,188,192);
  const std::array<std::string,3> tabs={label("SERVERS","SERVERY"),label("SESSION","RELACE"),label("SETTINGS","NASTAVENI")};
  for(unsigned i=0;i<tabs.size();++i){
   const float tx=x+.022f+float(i)*.266f;
   const bool current=i==p.tab;
   rect(tx,y+.122f,.254f,.052f,current?43u:26u,current?47u:31u,current?41u:36u,alpha(255));
   if(current)rect(tx,y+.170f,.254f,.004f,250,189,64,alpha(255));
   text(tx+.016f,y+.137f,tabs[i],.28f,.22f,current?250u:173u,current?189u:183u,current?64u:186u);
  }
  auto card=[&](const auto& row,size_t i,float rx,float ry,float rw,float rh,bool badge){
   const bool selected=i==p.selected,actionable=row.action!=0;
   rect(rx,ry,rw,rh,selected?43u:28u,selected?54u:34u,selected?45u:39u,alpha(245));
   if(selected)rect(rx,ry,.004f,rh,250,189,64,alpha(255));
   const auto tone=row.tone;
   std::string state;
   if(badge){
    switch(tone){
    case F10RowTone::Available:state=label("AVAILABLE","DOSTUPNE");break;
    case F10RowTone::Current:state=label("CURRENT","AKTUALNI");break;
    case F10RowTone::Full:state=label("FULL","PLNO");break;
    case F10RowTone::Locked:state=label("DISCONNECT FIRST","NEJDRIV SE ODPOJ");break;
    default:break;
    }
   }
   const float state_width=state.empty()?0.f:tone==F10RowTone::Locked?.133f:tone==F10RowTone::Full?.060f:.095f;
   const float title_width=rw-.026f-state_width;
   // A server may be named like a translated menu label. Preserve the
   // exact validated ASCII title (or IP) rather than translating metadata.
   const bool literal_title=badge&&tone!=F10RowTone::Plain&&tone!=F10RowTone::Empty;
   text(rx+.013f,ry+.007f,row.title,badge?.335f:.315f,title_width,actionable?242u:182u,actionable?246u:192u,actionable?241u:191u,literal_title);
   text(rx+.013f,ry+(rh>.07f?.043f:.030f),row.detail,.242f,rw-.025f,selected?231u:163u,selected?227u:177u,selected?200u:180u);
   if(!state.empty()){
    const bool good=tone==F10RowTone::Current||tone==F10RowTone::Available;
    const bool full=tone==F10RowTone::Full;
    rect(rx+rw-state_width-.009f,ry+.009f,state_width,.022f,good?32u:full?58u:44u,good?61u:full?48u:49u,good?45u:full?29u:52u,alpha(255));
    text(rx+rw-state_width-.004f,ry+.010f,state,.215f,state_width-.009f,good?103u:full?238u:171u,good?220u:full?184u:180u,good?155u:full?103u:181u);
   }
  };
  if(p.home&&rows.size()>=3){
   const float lx=x+.022f,lw=.489f,rx=x+.525f,rw=.283f;
   rect(lx,y+.194f,lw,.534f,21,27,30,alpha(255));
   rect(rx,y+.194f,rw,.534f,21,27,30,alpha(255));
   text(lx+.014f,y+.207f,p.title,.31f,lw-.028f,250,189,64);
   text(lx+.014f,y+.240f,p.subtitle,.25f,lw-.028f,167,182,186);
   text(rx+.014f,y+.207f,label("CONNECTION","PRIPOJENI"),.31f,rw-.028f,250,189,64);
   text(rx+.014f,y+.240f,label("Your session and actions","Tvoje relace a akce"),.24f,rw-.028f,167,182,186);
   for(size_t i=0;i<3;++i)card(rows[i],i,rx+.009f,y+.280f+float(i)*.096f,rw-.018f,.086f,false);
   rect(rx+.015f,y+.577f,rw-.030f,.001f,65,76,77,alpha(255));
   text(rx+.015f,y+.592f,p.held?(p.connected?label("Disconnect in Session to switch","Pro zmenu se odpoj v relaci"):label("Cancel in Session to switch","Pro zmenu zrus pripojovani")):label("Select a server or Quick connect","Vyber server nebo rychle pripojeni"),.24f,rw-.030f,172,186,185);

   if(rows.size()==3){
    rect(lx+.010f,y+.280f,lw-.020f,.081f,28,34,39,alpha(255));
    text(lx+.023f,y+.293f,p.scanning?label("Looking for replies...","Cekam na odpovedi..."):label("No discovered servers","Zadne nalezene servery"),.30f,lw-.046f,181,191,190);
    text(lx+.023f,y+.332f,label("Results will appear here","Vysledky se zobrazi zde"),.22f,lw-.046f,154,170,174);
   }else{
    const auto first=p.selected>=3+home_visible?std::min(p.selected-home_visible+1,rows.size()-home_visible):size_t(3);
    const auto end=std::min(first+home_visible,rows.size());
    bool discovery_rows=false;
    for(size_t i=first;i<end;++i){
     discovery_rows|=rows[i].tone!=F10RowTone::Empty;
     card(rows[i],i,lx+.009f,y+.280f+float(i-first)*.089f,lw-.024f,.079f,true);
    }
    if(discovery_rows){
     text(lx+.014f,y+.696f,std::to_string(first-2)+"-"+std::to_string(end-3)+label(" of "," z ")+std::to_string(rows.size()-3)+label(" LAN results"," LAN vysledku"),.22f,lw-.030f,159,172,173);
     if(rows.size()>3+home_visible){
      const float track=.346f;
      const float thumb=track*float(home_visible)/float(rows.size()-3);
      const float pos=(track-thumb)*float(first-3)/float(rows.size()-3-home_visible);
      rect(lx+lw-.008f,y+.280f,.003f,track,55,66,69,alpha(255));
      rect(lx+lw-.008f,y+.280f+pos,.003f,thumb,250,189,64,alpha(255));
     }
    }
   }
  }else{
   text(x+.028f,y+.207f,p.title,.31f,w-.056f,250,189,64);
   text(x+.028f,y+.240f,p.subtitle,.25f,w-.056f,164,182,186);
   const size_t first=p.selected>=list_visible?p.selected-list_visible+1:0;
   for(size_t i=first;i<rows.size()&&i<first+list_visible;++i)
    card(rows[i],i,x+.024f,y+.277f+float(i-first)*.061f,w-.048f,.055f,false);
  }
  // Separate notices from the footer and bound them to their own line;
  // no text-layer overlap for asynchronous permission confirmations.
  if(!p.notice.empty()||!p.secondary_notice.empty()){
   rect(x+.023f,y+.740f,w-.046f,.048f,37,43,40,alpha(255));
   text(x+.033f,y+.744f,p.notice,.23f,w-.066f,244,190,106);
   text(x+.033f,y+.768f,p.secondary_notice,.19f,w-.066f,181,192,191);
  }
  rect(x+.023f,y+.799f,w-.046f,.002f,69,82,83,alpha(255));
  text(x+.026f,y+.813f,p.top_level?label("LEFT/RIGHT  TABS    UP/DOWN  SELECT","VLEVO/VPRAVO  ZALOZKY    NAHORU/DOLU  VYBER"):label("UP/DOWN  SELECT    BACKSPACE  BACK","NAHORU/DOLU  VYBER    BACKSPACE  ZPET"),.245f,.49f,185,194,196);
  const bool actionable=p.selected<rows.size()&&rows[p.selected].action!=0;
  text(x+.535f,y+.813f,(actionable?(p.selected_verb.empty()?label("ENTER  OPEN","ENTER  OTEVRIT"):p.selected_verb):label("INFO ONLY","POUZE INFO"))+"    "+std::to_string(p.selected+1)+"/"+std::to_string(rows.size()),.245f,.273f,actionable?250u:155u,actionable?189u:172u,actionable?64u:174u);
  text(x+.026f,y+.851f,label("F10 CLOSE   /   F3 ACTIVITIES   /   F4 TRAINER (ACCESS RULES APPLY)","F10 ZAVRIT   /   F3 AKTIVITY   /   F4 TRAINER (DLE OPRAVNENI)"),.23f,w-.052f,250,189,64);
 }
};

struct AvatarChoice {const char* label;const char* model;};
inline constexpr AvatarChoice avatar_choices[]={{"Story character",""},{"Roman Bellic","IG_ROMAN"},{"Little Jacob","IG_JACOB"},{"Brucie Kibbutz","IG_BRUCIE"},{"Packie McReary","IG_PACKIE"},{"Mallorie","IG_MALLORIE"},{"Police officer","M_Y_COP"}};
inline uint32_t avatar_hash(std::string_view value){
 uint32_t h=0;for(char ch:value){h+=uint8_t(ch>='A'&&ch<='Z'?ch+32:ch);h+=h<<10;h^=h>>6;}h+=h<<3;h^=h>>11;h+=h<<15;return h;
}
struct AvatarPreference {
 size_t selected=0,session_selected=0;uint64_t session_id=0;bool session_allowed=false;
 bool choose(size_t i){if(i>=std::size(avatar_choices))return false;selected=i;return true;}
 void observe(uint64_t id,bool permitted){if(!permitted||!id||id!=session_id)session_selected=0;session_id=permitted?id:0;session_allowed=permitted&&id;}
 size_t visible_selected(bool lan)const{return lan?session_selected:selected;}
 template<class Valid> bool choose_session(size_t i,Valid valid){
  if(!session_allowed||!session_id||i>=std::size(avatar_choices))return false;
  if(i){const uint32_t h=avatar_hash(avatar_choices[i].model);if(!h||!valid(h))return false;}
  session_selected=i;return true;
 }
 template<class Valid> uint32_t advertised(uint32_t actual,Valid valid)const{
  if(!selected||selected>=std::size(avatar_choices))return actual;
  const uint32_t h=avatar_hash(avatar_choices[selected].model);return h&&valid(h)?h:actual;
 }
 template<class Valid> uint32_t advertised_session(uint32_t actual,uint64_t id,bool permitted,Valid valid){
  observe(id,permitted);if(!session_selected||session_selected>=std::size(avatar_choices))return actual;
  const uint32_t h=avatar_hash(avatar_choices[session_selected].model);if(!h||!valid(h)){session_selected=0;return actual;}return h;
 }
};
inline AvatarPreference avatar_preference;
// A failed/early-return playable frame must drop the session-only override.
struct AvatarFrameGuard {bool refreshed=false;~AvatarFrameGuard(){if(!refreshed)avatar_preference.observe(0,false);}};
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
 // Optional untrusted display metadata. Endpoint identity is IP:game port.
 std::string name{};
 std::string label()const{return ip+":"+std::to_string(port);}
 bool same(const Endpoint& b)const{return ip==b.ip&&port==b.port;}
 bool trusted()const{
  sockaddr_in a{};return inet_pton(AF_INET,ip.c_str(),&a.sin_addr)==1&&local(ntohl(a.sin_addr.s_addr))&&port>=1024&&port<=65535;
 }
};
inline bool valid_lan_name(std::string_view s){
 if(s.empty()||s.size()>32)return false;
 const auto alnum=[](unsigned char c){return (c>='A'&&c<='Z')||(c>='a'&&c<='z')||(c>='0'&&c<='9');};
 if(!alnum(static_cast<unsigned char>(s.front()))||!alnum(static_cast<unsigned char>(s.back())))return false;
 for(unsigned char c:s)if(!alnum(c)&&c!=' '&&c!='-'&&c!='_')return false;
 return true;
}
inline bool parse_discovery_endpoint(const uint8_t* b,size_t n,uint32_t source,int ms,Endpoint& e){
 if(!b||n<32||!local(source)||ms<0)return false;
 const uint32_t a=uint32_t(b[24])<<24|uint32_t(b[25])<<16|uint32_t(b[26])<<8|uint32_t(b[27]);
 const unsigned port=unsigned(b[28])<<8|unsigned(b[29]);
 if(!local(a)||(a>>24==127&&source>>24!=127)||port<1024||b[31]!=4||b[30]>4)return false;
 char ip[16]{};std::snprintf(ip,sizeof ip,"%u.%u.%u.%u",unsigned(b[24]),unsigned(b[25]),unsigned(b[26]),unsigned(b[27]));
 e={ip,port,b[30],ms,{}};return true;
}
inline bool parse_discovery(const uint8_t* b,size_t n,const std::array<uint8_t,24>& q,uint32_t source,int ms,Endpoint& e){
 if(!b||n!=32||std::memcmp(q.data(),"LLN3FIND",8)||std::memcmp(b,"LLN3HERE",8)||std::memcmp(b+8,q.data()+8,16))return false;
 return parse_discovery_endpoint(b,n,source,ms,e);
}
inline bool parse_named_discovery(const uint8_t* b,size_t n,const std::array<uint8_t,24>& q,uint32_t source,int ms,Endpoint& e){
 if(!b||n<34||n>65||std::memcmp(q.data(),"LLN3NAME",8)||std::memcmp(b,"LLN3NAMR",8)||
    std::memcmp(b+8,q.data()+8,16)||size_t(b[32])!=n-33)return false;
 const std::string_view name(reinterpret_cast<const char*>(b+33),n-33);
 if(!valid_lan_name(name))return false;
 Endpoint candidate;
 if(!parse_discovery_endpoint(b,n,source,ms,candidate))return false;
 candidate.name=std::string(name);e=std::move(candidate);return true;
}
// Real game discovery is private LAN, while portable test fixtures select
// LoopbackOnly explicitly and never emit a broadcast or configured-IP packet.
enum class DiscoveryScope {Lan,LoopbackOnly};
class Browser {
 static constexpr size_t max_rows=24,max_pending_names=24;
 static constexpr unsigned discovery_port=27891;
 Socket fd=invalid;
#ifdef _WIN32
 bool winsock=false;
#endif
 struct Responder{uint32_t ip=0;unsigned port=0;bool operator==(const Responder&)const=default;};
 struct NameReply{Endpoint endpoint;Responder responder;};
 std::array<uint8_t,24> query{},named_query{};
 std::array<Responder,max_rows> responders{};
 std::vector<NameReply> pending_names;
 Clock::time_point started{},name_due{};
 Endpoint probe_target{};
 DiscoveryScope scope_=DiscoveryScope::Lan;
 bool named_ready=false,named_sent=false;
 void send_queries(const std::array<uint8_t,24>& q){
  auto send_query=[&](const char* ip){
   sockaddr_in a{};a.sin_family=AF_INET;a.sin_port=htons(discovery_port);
   if(inet_pton(AF_INET,ip,&a.sin_addr)==1)
    (void)sendto(fd,reinterpret_cast<const char*>(q.data()),int(q.size()),0,reinterpret_cast<sockaddr*>(&a),sizeof a);
  };
  if(scope_==DiscoveryScope::Lan)send_query("255.255.255.255");
  send_query("127.0.0.1");
  if(scope_==DiscoveryScope::Lan&&probe_target.ip!="127.0.0.1"&&probe_target.trusted())send_query(probe_target.ip.c_str());
 }
 bool permitted_endpoint(const Endpoint& e)const{
  // Loopback fixtures must not discover or select a real LAN endpoint even
  // if a synthetic response were to advertise one.
  if(scope_!=DiscoveryScope::LoopbackOnly)return true;
  sockaddr_in address{};return inet_pton(AF_INET,e.ip.c_str(),&address.sin_addr)==1&&(ntohl(address.sin_addr.s_addr)>>24)==127;
 }
 void accept_legacy(Endpoint e,Responder responder){
  if(!permitted_endpoint(e)||results.size()>=max_rows)return;
  if(std::any_of(results.begin(),results.end(),[&](const Endpoint& a){return a.same(e);}))return;
  // Only this legacy reply establishes the row, all connection metadata
  // and the responder. A name received first may annotate it, never replace it.
  for(const auto& pending:pending_names)if(pending.responder==responder&&pending.endpoint.same(e)){
   e.name=pending.endpoint.name;break;
  }
  responders[results.size()]=responder;
  results.push_back(std::move(e));
 }
 void accept_name(Endpoint e,Responder responder){
  if(!permitted_endpoint(e))return;
  for(size_t i=0;i<results.size()&&i<responders.size();++i)if(results[i].same(e)){
   if(responders[i]==responder&&results[i].name.empty())results[i].name=std::move(e.name);
   return; // never replace legacy count, address, ping or responder
  }
  if(pending_names.size()>=max_pending_names)return;
  if(std::none_of(pending_names.begin(),pending_names.end(),[&](const NameReply& n){return n.responder==responder&&n.endpoint.same(e);}))
   pending_names.push_back({std::move(e),responder});
 }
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
  stop();results.clear();pending_names.clear();responders={};started={};name_due={};named_ready=named_sent=false;
  scope_=scope;probe_target=target;
#ifdef _WIN32
  if(!winsock){WSADATA w{};if(WSAStartup(MAKEWORD(2,2),&w))return;winsock=true;}
#endif
  fd=socket(AF_INET,SOCK_DGRAM,IPPROTO_UDP);if(fd==invalid)return;
  int yes=1;
  if(!nonblocking(fd)||(scope==DiscoveryScope::Lan&&setsockopt(fd,SOL_SOCKET,SO_BROADCAST,reinterpret_cast<const char*>(&yes),sizeof yes)!=0)){stop();return;}
  std::memcpy(query.data(),"LLN3FIND",8);
  try{std::random_device r;for(size_t i=8;i<query.size();++i)query[i]=uint8_t(r());}catch(...){stop();return;}
  // The additive probe uses independent entropy. If unavailable or equal
  // to the legacy nonce, retain a usable legacy-only scan.
  std::memcpy(named_query.data(),"LLN3NAME",8);
  try{
   std::random_device r;for(size_t i=8;i<named_query.size();++i)named_query[i]=uint8_t(r());
   named_ready=std::memcmp(query.data()+8,named_query.data()+8,16)!=0;
  }catch(...){named_ready=false;}
  started=Clock::now();send_queries(query);
  name_due=Clock::now()+std::chrono::milliseconds(40);
 }
 void poll(Clock::time_point now){
  if(fd==invalid||now<started)return;
  if(now-started>=std::chrono::milliseconds(1400)){stop();return;}
  for(int i=0;i<16;++i){
   const auto received=std::max(now,Clock::now());
   if(received-started>=std::chrono::milliseconds(1400)){stop();return;}
   const int elapsed=int(std::chrono::duration_cast<std::chrono::milliseconds>(received-started).count());
   std::array<uint8_t,128> b{};sockaddr_in source{};
#ifdef _WIN32
   int len=sizeof source;
#else
   socklen_t len=sizeof source;
#endif
   auto n=recvfrom(fd,reinterpret_cast<char*>(b.data()),int(b.size()),0,reinterpret_cast<sockaddr*>(&source),&len);
   if(n<0)break;
   if(static_cast<size_t>(len)<sizeof source||source.sin_family!=AF_INET||ntohs(source.sin_port)!=discovery_port)continue;
   const Responder responder{ntohl(source.sin_addr.s_addr),ntohs(source.sin_port)};
   if(scope_==DiscoveryScope::LoopbackOnly&&responder.ip>>24!=127)continue;
   Endpoint e;
   if(parse_discovery(b.data(),size_t(n),query,responder.ip,elapsed,e))accept_legacy(std::move(e),responder);
   else if(named_sent&&parse_named_discovery(b.data(),size_t(n),named_query,responder.ip,elapsed,e))
    accept_name(std::move(e),responder);
  }
  // No timer wait or blocking read in the game frame. The next eligible
  // frame sends names after at least 40 ms; the same deadline bounds both.
  const auto phase_now=Clock::now();
  if(phase_now-started>=std::chrono::milliseconds(1400)){stop();return;}
  if(named_ready&&!named_sent&&now>=name_due&&phase_now>=name_due){named_sent=true;send_queries(named_query);}
 }
};
inline std::string wanted_observation_detail(const HostWantedObservation& v,bool cz){
 if(!v.present||!valid_wanted_level(v.level))return cz?"Nedostupne / neaktualni":"Unavailable / stale";
 return std::string(cz?"Pozorovano: ":"Observed: ")+std::to_string(v.level)+" / 6";
}
template<class Rect,class Text>void draw_host_wanted_hud(const HostWantedObservation& v,bool cz,Rect rect,Text text){
 if(!v.present||!valid_wanted_level(v.level))return;
 constexpr float x=.73f,y=.35f,w=.235f,h=.053f;
 rect(x,y,w,h,22,23,25,206);rect(x,y,.003f,h,250,189,64,245);
 text(x+.009f,y+.005f,cz?"HLEDANOST HOSTITELE":"HOST WANTED LEVEL",.245f,250,189,64);
 text(x+.009f,y+.028f,wanted_observation_detail(v,cz),.235f,245,245,240);
}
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
 template<class C> static bool permission_edit_blocked(C& client,Clock::time_point now){
  if constexpr(requires { client.acl_edit_blocked(now); })return client.acl_edit_blocked(now);
  const auto status=permission_write_view(client,now);
  return status==WriteView::Pending||status==WriteView::Unconfirmed;
 }
 template<class C> static bool permission_retry_available(C& client,Clock::time_point now){
  if constexpr(requires { client.acl_retry_available(now); })return client.acl_retry_available(now);
  return false;
 }
 template<class C> static bool permission_retry(C& client,Clock::time_point now){
  if constexpr(requires { client.retry_acl(now); })return client.retry_acl(now);
  return false;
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
 struct Row{std::string title,detail;int action;uint64_t peer=0;uint32_t invitation=0;uint8_t code=0;F10RowTone tone=F10RowTone::Plain;};
 Row social_armed_{};
 enum {Join=1,Scan,PlayerList,Options,Invite,Leave,Close,Back,ToggleCars,Host,StopHost,CopyInvite,HostOptions,ACLDefaultHeal,ACLDefaultVehicle,ACLDefaultUnarmed,ACLDefaultAvatar,ACLPlayerHeal,ACLPlayerVehicle,ACLPlayerUnarmed,ACLPlayerAvatar,ACLPlayerInherit,ACLRetry,ChatOpen,SocialOpen,SocialInvite,SocialRespond,SocialStats,KickOpen,KickNow,SessionOpen,ACLDefaultCheats,ACLPlayerCheats,Choose=100,ACLChoose=200};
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
  const bool permission_pending=write_view==WriteView::Pending;
  const bool permission_locked=permission_edit_blocked(client,now);
  const bool retry_available=own_acl&&permission_retry_available(client,now);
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
  // The configured grant is not effective trainer access. During a mission
  // or event the relay accepts configuration changes but suspends their
  // effect; the local network gate can also observe the event before LLA1.
  const bool trainer_paused=acl.supported&&(acl.suspended||client.story(now).active||client.modules(now).race_active);
  const auto paused_suffix=trainer_paused?label(" / TRAINER PAUSED"," / TRAINER POZASTAVEN"):std::string{};
  // Atomic bulk grant for supported LAN trainer actions only. Avatar is
  // independent; an individual override never changes with the default.
  const uint16_t cheat_bits=acl.supported&aclLegacy;
  const auto cheat_toggle=[&](uint16_t configured){
   return uint16_t(configured&cheat_bits?configured&~cheat_bits:configured|cheat_bits);
  };
  const auto cheat_state=[&](uint16_t rights){
   const uint16_t granted=rights&cheat_bits;
   return !cheat_bits?label("Unavailable","Nedostupne"):!granted?label("OFF","VYPNUTO"):
    granted==cheat_bits?label("ON","ZAPNUTO"):label("PARTIAL","CASTECNE");
  };
  const auto cheat_detail=[&](uint16_t rights,bool editing){
   return cheat_state(rights)+(editing?(rights&cheat_bits?label(" / Enter OFF"," / Enter vypnout"):label(" / Enter ON"," / Enter zapnout")):std::string{})+
    (trainer_paused?label(" / paused"," / pozastaveno"):std::string{});
  };
  const auto grant_detail=[&](uint16_t rights,uint16_t bit){
   return label("Grant: ","Nastaveni: ")+state_label(rights,bit)+(trainer_paused?label(" / paused"," / pozastaveno"):"");
  };
  const auto effective_detail=[&](const ACLRow* row,uint16_t effective,uint16_t bit,bool self){
   return label("Grant: ","Nastaveni: ")+(row?state_label(row->configured,bit):label("Unknown","Nezname"))+
    (self?label(" / Session: "," / Relace: "):label(" / Relay: "," / Server: "))+state_label(effective,bit);
  };
  const auto acl_name=[&](uint64_t id){
   auto name=id==client.identity()?label("You / host","Ty / hostitel"):client.peer_nickname(id);
   char number[24]{};std::snprintf(number,sizeof number," #%04X",unsigned(id&0xffffu));
   return (name.empty()?label("Player","Hrac"):name)+number;
  };
  const ACLRow* selected_acl=nullptr;const ACLRow* own_acl_row=nullptr;
  for(size_t i=0;i<acl.count;++i){
   if(acl.rows[i].id==selected_acl_player_)selected_acl=&acl.rows[i];
   if(acl.rows[i].id==client.identity())own_acl_row=&acl.rows[i];
  }
  std::vector<Row> rows;
  std::string subtitle;
  if(page==Home){
   subtitle=browser.scanning()?label("Finding LAN sessions...","Hledam mistni relace..."):
    browser.fresh(now)?label("LAN discovery results (last scan)","Vysledky posledniho hledani LAN"):
    label("Refresh to find nearby LAN sessions","Obnov pro vyhledani mistnich her");
   const bool target_ok=target_.trusted(),launcher_ok=!request_path_.empty();
   if(session_held)rows.push_back({connected?label("Current LAN session","Aktualni LAN relace"):label("Connection in progress","Probiha pripojovani"),
    target_.label()+label(" / Open session controls"," / Otevrit ovladani relace"),SessionOpen});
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
     const bool named=valid_lan_name(endpoint.name);
     const std::string detail=(named?endpoint.label()+"   /   ":"")+std::to_string(endpoint.count)+"/4   "+std::to_string(endpoint.ping)+
       label(" ms discovery"," ms odezva hledani");
     rows.push_back({named?endpoint.name:endpoint.label(),detail,current?SessionOpen:session_held||full?0:Choose+int(i)});
     rows.back().tone=current?F10RowTone::Current:session_held?F10RowTone::Locked:full?F10RowTone::Full:F10RowTone::Available;
    }
   }
   if(!browser.scanning()&&(!browser.fresh(now)||browser.results.empty())){
    rows.push_back({label("No current LAN results","Zadne aktualni LAN vysledky"),session_held?label("Refresh or open current session","Obnov nebo otevri aktualni relaci"):label("Refresh or use Quick connect","Obnov nebo pouzij rychle pripojeni"),0});
    rows.back().tone=F10RowTone::Empty;
   }
  }else if(page==Session){
   if(connected){
    const auto host_story=client.story(now);
    subtitle=(own_acl?label("Host","Hostitel"):acl.supported&&acl.host?label("Guest","Host"):label("Role unknown","Role nezname"))+
     " / "+(host_story.id?(host_story.active?label("Host mission active","Hostitel v misi"):label("Host free roam","Hostitel mimo misi")):label("Host activity unknown","Aktivita hostitele neznama"));
   }else subtitle=session_held?label("Connection in progress / cancel below","Probiha pripojovani / lze zrusit nize"):label("Join a LAN session first","Nejdrive se pripoj k LAN");
   rows={{label("Players","Hraci"),connected?label("Session players","Hraci v relaci"):label("Not connected","Nepripojeno"),connected?PlayerList:0},
    {label("Permissions","Opravneni"),!connected?label("Not connected","Nepripojeno"):own_acl?(trainer_paused?label("Manage grants / trainer paused","Spravovat opravneni / trainer pozastaven"):label("LAN cheats, avatar, players","LAN cheaty, avatar, hraci")):acl.supported?(trainer_paused?label("View grants / trainer paused","Zobrazit opravneni / trainer pozastaven"):label("Your LAN cheats and avatar","Tvoje LAN cheaty a avatar")):label("Waiting for compatible server","Cekam na kompatibilni server"),connected?HostOptions:0},
    {label("LAN chat","LAN chat"),connected?label("Text messages in your session","Textove zpravy v relaci"):label("Not connected","Nepripojeno"),connected?ChatOpen:0},
    {label("Invites and statistics","Pozvanky a statistiky"),connected?label("Invites and counters","Pozvanky a udaje"):label("Not connected","Nepripojeno"),connected?SocialOpen:0},
    {label("Share server address","Sdilet adresu serveru"),target_.trusted()?target_.label():label("No configured address","Zadna nastavena adresa"),target_.trusted()?Invite:0},
    {session_held&&!connected?label("Cancel connection","Zrusit pripojovani"):label("Disconnect","Odpojit"),session_held?label("Leave session","Opustit relaci"):label("Not connected","Nepripojeno"),session_held?Leave:0},
    {label("Stop local hosting","Ukoncit mistni hostovani"),request_path_.empty()?label("Open desktop launcher first","Nejdrive otevri launcher"):label("Stop local relay","Zastavit mistni server"),request_path_.empty()?0:StopHost}};
   rows.push_back({label("Local guest story guard","Mistni ochrana pribehu"),guest_guard_status_detail(
    guest_mission_gate().status(host_story_guard_enabled(),active_,connected,client.identity(),client.story(now)),czech_ui()),0});
   rows.push_back({label("Shared world","Sdileny svet"),shared_world_detail(shared_world_status(),connected,now,czech_ui()),0});
  }else if(page==Players){
   subtitle=connected?"LIVE SESSION":"NOT CONNECTED";
   if(connected){rows.push_back({"You",client.nickname().empty()?"Local player":client.nickname(),0});for(const auto& p:client.peers)if(p.id&&now-p.seen<std::chrono::seconds(3)){char id[24]{};std::snprintf(id,sizeof id,"Player %04X",unsigned(p.id&0xffffu));auto nickname=client.peer_nickname(p.id);rows.push_back({nickname.empty()?std::string(id):nickname,p.goal.car?(p.goal.seat?"Passenger":"Driving"):"On foot",0});}}
   if(connected&&wanted_hud_enabled())rows.push_back({label("Host wanted (observed)","Hledanost hostitele (pozorovano)"),wanted_observation_detail(client.host_wanted(now),czech_ui()),0});
   if(connected){const auto story=client.story(now);rows.push_back({"Host story",story.id?(story.active?"Host mission active":"Host free roam"):"Host story unavailable",0});if(story.active){const auto label=mission_script_label(client.observed_host_mission(now));rows.push_back({"Observed mission script",label.empty()?"Script unknown / ambiguous":std::string(label),0});}const auto cue=client.observed_host_mission_cue(now);if(cue)rows.push_back({"Host mission presentation",cue==2?"Presentation playing (observed)":"Presentation idle (observed)",0});}
   rows.push_back({label("Local guest story guard","Mistni ochrana pribehu"),guest_guard_status_detail(
    guest_mission_gate().status(host_story_guard_enabled(),active_,connected,client.identity(),client.story(now)),czech_ui()),0});
   rows.push_back({"Back",label("Session","Relace"),Back});
  }else if(page==HostSettings){
   subtitle=(own_acl?label("HOST / LAN PERMISSIONS","HOSTITEL / OPRAVNENI LAN"):label("YOUR TRAINER PERMISSIONS","TVA OPRAVNENI TRAINERU"))+paused_suffix;
   if(!acl.supported)rows.push_back({label("Waiting for compatible server","Cekam na kompatibilni server"),label("Trainer locked until permission arrives","Trainer zamcen do potvrzeni"),0});
   else if(own_acl){
    rows.push_back({label("Default LAN cheats (inherited)","Vychozi LAN cheaty (dedene)"),cheat_detail(acl.default_rights,!permission_locked),permission_locked||!cheat_bits?0:ACLDefaultCheats});
    rows.push_back({label("Default: heal + armour","Vychozi: zivot a vesta"),grant_detail(acl.default_rights,aclHeal),permission_locked?0:ACLDefaultHeal});
    rows.push_back({label("Default: repair own car","Vychozi: oprava vlastniho auta"),grant_detail(acl.default_rights,aclVehicle),permission_locked?0:ACLDefaultVehicle});
    rows.push_back({label("Default: equip unarmed","Vychozi: schovat zbran"),grant_detail(acl.default_rights,aclUnarmed),permission_locked?0:ACLDefaultUnarmed});
    if(acl.supported&aclAvatar)rows.push_back({label("Default: peer appearance","Vychozi: vzhled pro spoluhrace"),grant_detail(acl.default_rights,aclAvatar),permission_locked?0:ACLDefaultAvatar});
    for(size_t i=0;i<acl.count;++i){const auto& r=acl.rows[i];rows.push_back({acl_name(r.id),r.override_set?label("Individual permissions","Vlastni opravneni"):label("Inherits default","Dedi vychozi"),ACLChoose+int(i)});}
   }else{
    rows.push_back({label("LAN cheats","LAN cheaty"),label("Grant: ","Nastaveni: ")+(own_acl_row?cheat_state(own_acl_row->configured):label("Unknown","Nezname"))+
     label(" / Session: "," / Relace: ")+cheat_state(client.trainer_rights(now)),0});
    rows.push_back({label("Heal + armour","Zivot a vesta"),effective_detail(own_acl_row,client.trainer_rights(now),aclHeal,true),0});
    rows.push_back({label("Repair own car","Oprava vlastniho auta"),effective_detail(own_acl_row,client.trainer_rights(now),aclVehicle,true),0});
    rows.push_back({label("Equip unarmed","Schovat zbran"),effective_detail(own_acl_row,client.trainer_rights(now),aclUnarmed,true),0});
    if(acl.supported&aclAvatar)rows.push_back({label("Peer appearance","Vzhled pro spoluhrace"),effective_detail(own_acl_row,client.trainer_rights(now),aclAvatar,true),0});
   }
   if(retry_available)rows.push_back({label("Retry exact unconfirmed permission","Zopakovat puvodni zmenu opravneni"),label("Same request only; no new edits yet","Pouze puvodni zmena; nove zmeny zamceny"),ACLRetry});
   if(trainer_paused||(acl.suspended&&acl.supported))rows.push_back({label("Permissions suspended","Opravneni pozastavena"),label("Mission or race in progress","Probiha mise nebo zavod"),0});
   rows.push_back({"Back",label("Session","Relace"),Back});
  }else if(page==PlayerPermissions){
   subtitle=(selected_acl?acl_name(selected_acl->id):label("Player left","Hrac se odpojil"))+paused_suffix;
   if(own_acl&&selected_acl){
    const bool editing_self=selected_acl->id==client.identity();
    const uint16_t effective=editing_self?client.trainer_rights(now):selected_acl->effective;
    rows={{label("Player LAN cheats","LAN cheaty hrace"),cheat_detail(selected_acl->configured,!permission_locked)+
      label(" / Effective: "," / Ucinne: ")+cheat_state(effective),permission_locked||!cheat_bits?0:ACLPlayerCheats},{label("Heal + armour","Zivot a vesta"),effective_detail(selected_acl,effective,aclHeal,editing_self),permission_locked?0:ACLPlayerHeal},{label("Repair own car","Oprava vlastniho auta"),effective_detail(selected_acl,effective,aclVehicle,editing_self),permission_locked?0:ACLPlayerVehicle},{label("Equip unarmed","Schovat zbran"),effective_detail(selected_acl,effective,aclUnarmed,editing_self),permission_locked?0:ACLPlayerUnarmed}};
    if(acl.supported&aclAvatar)rows.push_back({label("Peer appearance","Vzhled pro spoluhrace"),effective_detail(selected_acl,effective,aclAvatar,editing_self),permission_locked?0:ACLPlayerAvatar});
    rows.push_back({label("Inherit server default","Dedit vychozi server"),selected_acl->override_set?label("Individual override","Vlastni nastaveni"):label("Already inherited","Jiz dedi"),(permission_locked||!selected_acl->override_set)?0:ACLPlayerInherit});
   }
   if(retry_available)rows.push_back({label("Retry exact unconfirmed permission","Zopakovat puvodni zmenu opravneni"),label("Same original request; no new edits yet","Pouze puvodni zmena; nove zmeny zamceny"),ACLRetry});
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
  // A sampled navigation edge must never execute the newly selected action.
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
   else if(a==ACLRetry){
    if(retry_available&&permission_retry(client,now))notice_=label("Exact permission request retried","Puvodni zmena opravneni znovu odeslana");
    else notice_=label("Retry unavailable; wait for confirmation or reconnect","Nelze zopakovat; pockej nebo se pripoj znovu");
   }
   else if(a==ACLDefaultCheats||a==ACLPlayerCheats){
    const bool player=a==ACLPlayerCheats;
    if(own_acl&&!permission_locked&&cheat_bits&&(!player||selected_acl)&&
      client.send_acl(player?ACLCommand::SetPlayer:ACLCommand::SetDefault,now,
      cheat_toggle(player?selected_acl->configured:acl.default_rights),player?selected_acl->id:0))
     notice_=label("Permission request sent","Zmena opravneni odeslana");
    else notice_=label("Wait for server, then retry","Pockej na server a zkus znovu");
   }
   else if(a>=ACLDefaultHeal&&a<=ACLDefaultAvatar){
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
    if(!session_held&&!up&&!down&&armed_server_valid_&&armed_server_.same(endpoint)&&browser.fresh(now)&&endpoint.trusted()&&endpoint.count<4){
     target_=endpoint;a=Join;
    }else notice_=label("Server selection changed; press Enter again","Vyber serveru se zmenil; stiskni Enter znovu");
   }
   if(a==Join&&!session_held){trainer_session_rights=0;client.disconnect();active_=true;shown=false;browser.stop();armed_server_valid_=false;}
  }

  if(page==presented_page&&page==Social&&cursor<rows.size())social_armed_=rows[cursor];else social_armed_={};
  armed_server_valid_=shown&&page==presented_page&&page==Home&&rows[cursor].action>=Choose&&
    size_t(rows[cursor].action-Choose)<browser.results.size();
  if(armed_server_valid_)armed_server_=browser.results[size_t(rows[cursor].action-Choose)];
  F10Presentation presentation{};
  presentation.shown=shown;
  presentation.home=presented_page==Home;
  presentation.top_level=top_level(presented_page);
  presentation.scanning=browser.scanning();
  presentation.held=session_held;
  presentation.connected=connected;
  presentation.tab=tab_index(presented_page);
  presentation.selected=presented_cursor;
  presentation.openness=open_amount_;
  presentation.status=connected?label("CONNECTED","PRIPOJENO"):active_?label("WAITING FOR RELAY","CEKAM NA SERVER"):label("NOT CONNECTED","NEPRIPOJENO");
  unsigned count=connected?1u:0u;
  if(connected)for(const auto& peer:client.peers)if(peer.id&&now>=peer.seen&&now-peer.seen<std::chrono::seconds(3))++count;
  presentation.stats=label("Players seen: ","Videno hracu: ")+(connected?std::to_string(count):"--")+
   "   RTT "+(connected&&client.ping_ms()>=0?std::to_string(client.ping_ms())+" ms":"--");
  presentation.title=presented_page==Home?label("LAN SERVER BROWSER","MISTNI SERVERY"):presented_page==Session?label("SESSION CONTROLS","OVLADANI RELACE"):presented_page==Players?label("PLAYERS","HRACI"):presented_page==Settings?label("SETTINGS","NASTAVENI"):presented_page==Social?label("SOCIAL","SPOLECENSTVI"):presented_page==HostSettings||presented_page==PlayerPermissions||presented_page==KickConfirm?label("PERMISSIONS","OPRAVNENI"):label("INVITES","POZVANKY");
  presentation.subtitle=subtitle;
  const int focused_action=rows[presented_cursor].action;
  if(focused_action==Join||(focused_action>=Choose&&focused_action<Choose+24))presentation.selected_verb=label("ENTER  JOIN","ENTER  PRIPOJIT");
  else if(focused_action==Scan)presentation.selected_verb=label("ENTER  REFRESH","ENTER  OBNOVIT");
  else if(focused_action==Host)presentation.selected_verb=label("ENTER  HOST","ENTER  ZALOZIT");
  else if(focused_action==SessionOpen)presentation.selected_verb=label("ENTER  SESSION","ENTER  RELACE");
  else if(focused_action==Leave)presentation.selected_verb=connected?label("ENTER  DISCONNECT","ENTER  ODPOJIT"):label("ENTER  CANCEL","ENTER  ZRUSIT");
  else if(focused_action==StopHost)presentation.selected_verb=label("ENTER  REQUEST STOP","ENTER  ZADAT STOP");
  else if(focused_action==CopyInvite)presentation.selected_verb=label("ENTER  COPY","ENTER  KOPIROVAT");
  else if(focused_action==ToggleCars)presentation.selected_verb=label("ENTER  CHANGE","ENTER  ZMENIT");
  else if((focused_action>=ACLDefaultHeal&&focused_action<=ACLPlayerInherit)||focused_action==ACLDefaultCheats||focused_action==ACLPlayerCheats||focused_action==ACLRetry||focused_action==KickNow)
   presentation.selected_verb=label("ENTER  REQUEST","ENTER  POZADAT");
  presentation.notice=notice_;
  if(presented_page==HostSettings||presented_page==PlayerPermissions){
   if(permission_pending){
    presentation.notice=label("Permission request sent","Zmena opravneni odeslana");
    presentation.secondary_notice=label("Awaiting server confirmation","Cekam na potvrzeni serveru");
   }else if(write_view==WriteView::Confirmed)presentation.notice=label("Permission confirmed by server","Opravneni potvrzeno serverem");
   else if(write_view==WriteView::Unconfirmed&&permission_locked)presentation.notice=retry_available?
    label("Unconfirmed; retry exact request or wait","Nepotvrzeno; zopakuj puvodni zmenu nebo pockej"):
    label("Unconfirmed; wait or reconnect","Nepotvrzeno; pockej nebo se pripoj znovu");
  }
  F10Layout::draw(presentation,rows,rect,render);
 }
};
}
