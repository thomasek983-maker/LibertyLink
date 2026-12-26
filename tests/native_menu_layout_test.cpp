// SPDX-License-Identifier: GPL-3.0-only
// Deterministic F10 draw-command fixture. No real server or GTA assets.
#include "../game-adapters/liberty-pro-max/llmp_minigames.h"
#include <cassert>
#include <iomanip>
#include <iostream>
#include <sstream>
using namespace llmp_native;

struct DisplayRow {
 std::string title,detail;int action=0;F10RowTone tone=F10RowTone::Plain;
};
struct CapturedText {float x,y,scale;std::string value;};
struct DrawFixture {
 std::vector<CapturedText> words;
 std::ostringstream svg;
 unsigned rectangles=0;
 float panel_x=0,panel_y=0,panel_w=0,panel_h=0;
 explicit DrawFixture(bool preview=false){
  svg.imbue(std::locale::classic());svg<<std::fixed<<std::setprecision(3);
  if(preview)svg<<"<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"1600\" height=\"940\" viewBox=\"0 0 1600 940\">\n"
   "<rect width=\"1600\" height=\"940\" fill=\"#0e1418\"/>\n"
   "<text x=\"30\" y=\"27\" font-family=\"DejaVu Sans,sans-serif\" font-size=\"15\" fill=\"#b9c6cc\">LIBERTYLINK F10 / DRAW-COMMAND PREVIEW / SYNTHETIC LAN DATA / NOT GTA CAPTURE</text>\n"
   "<g transform=\"translate(0 40)\">\n";
 }
 static std::string escape(const std::string& s){
  std::string out;
  for(char c:s)switch(c){case '&':out+="&amp;";break;case '<':out+="&lt;";break;case '>':out+="&gt;";break;default:out+=c;}
  return out;
 }
 void rect(float x,float y,float w,float h,unsigned r,unsigned g,unsigned b,unsigned a){
  assert(std::isfinite(x)&&std::isfinite(y)&&w>0&&h>0&&x>=0&&y>=0&&x+w<=1.001f&&y+h<=1.001f);
  assert(r<=255&&g<=255&&b<=255&&a<=255);++rectangles;
  if(rectangles==2){panel_x=x;panel_y=y;panel_w=w;panel_h=h;}
  svg<<"<rect x=\""<<1600*x<<"\" y=\""<<900*y<<"\" width=\""<<1600*w<<"\" height=\""<<900*h
     <<"\" fill=\"rgb("<<r<<","<<g<<","<<b<<")\" fill-opacity=\""<<float(a)/255<<"\"/>\n";
 }
 void text(float x,float y,const std::string& s,float scale,unsigned r,unsigned g,unsigned b){
  assert(x>=0&&y>=0&&x<1&&y<1&&std::isfinite(scale)&&scale>0&&s.size()<=124);
  assert(r<=255&&g<=255&&b<=255);
  words.push_back({x,y,scale,s});assert(words.size()<=F10Layout::text_budget);
  // Approximate screen font solely for the preview. The game draw callback
  // retains the exact original coordinates and scale; this is not GTA text.
  const float font=62.f*scale;
  svg<<"<text x=\""<<1600*x<<"\" y=\""<<900*y+font*.85f<<"\" font-family=\"DejaVu Sans,sans-serif\" font-size=\""<<font
     <<"\" fill=\"rgb("<<r<<","<<g<<","<<b<<")\">"<<escape(s)<<"</text>\n";
 }
 bool has(std::string_view s)const{for(const auto& word:words)if(word.value.find(s)!=std::string::npos)return true;return false;}
 float find_x(std::string_view s)const{
  for(const auto& word:words)if(word.value==s)return word.x;
  assert(false&&"expected text not drawn");return 0;
 }
 void save(const char* path){std::ofstream out(path);assert(out);out<<svg.str()<<"</g>\n</svg>\n";assert(out);}
 template<class Rows>void draw(const F10Presentation& p,const Rows& rows){
  F10Layout::draw(p,rows,[&](auto... a){rect(a...);},[&](auto... a){text(a...);});
 }
};
static void audit_pixel_bounds(const DrawFixture& draw){
 assert(draw.panel_w>0&&draw.panel_h>0);
 // The normalized budget is checked at both common 16:9 sizes, using the
 // conservative shared text width and a conservative estimated line height.
 // Actual GTA font metrics still need live-platform acceptance.
 for(const auto& size:std::array<std::pair<unsigned,unsigned>,2>{std::pair{1280u,720u},std::pair{854u,480u}}){
  const auto [width,height]=size;
  const float right=draw.panel_x+draw.panel_w,bottom=draw.panel_y+draw.panel_h;
  for(const auto& text:draw.words){
   assert(std::floor(text.x*width)>=std::floor(draw.panel_x*width));
   assert(std::floor(text.y*height)>=std::floor(draw.panel_y*height));
   assert(std::ceil((text.x+F10Layout::estimate(text.value,text.scale))*width)<=std::floor((right-.004f)*width)+1);
   assert(std::ceil((text.y+text.scale*.07f)*height)<=std::floor(bottom*height)+1);
  }
 }
}
static void audit_minigame_draw_bounds(){
 const auto now=Clock::time_point{}+std::chrono::seconds(30);
 auto check=[&](const DrawFixture& draw,float right){
  audit_pixel_bounds(draw);
  // Both 16:9 screen sizes deliberately use the actual shared draw
  // command coordinates. This is an estimated width audit, not font QA.
  for(const auto width:std::array<unsigned,2>{1280,854}){
   const CapturedText* footer=nullptr;const CapturedText* position=nullptr;
   for(const auto& item:draw.words){
    const float end=item.x+F10Layout::estimate(item.value,item.scale);
    assert(std::ceil(end*width)<=std::floor((right-.004f)*width)+1);
    if(item.value.find("F3 / BACKSPACE")==0&&item.value.find("ENTER")!=std::string::npos)footer=&item;
    if(item.value.ends_with("/35"))position=&item;
   }
   if(footer&&position)assert(std::ceil((footer->x+F10Layout::estimate(footer->value,footer->scale))*width)<std::floor(position->x*width));
  }
 };
 MiniGamesMenu local;local.toggle();
 for(unsigned i=0;i<4;++i){
  DrawFixture frame;MiniGameKeyFrame keys;if(i)keys.hit[0x28]=true;
  local.frame(now,MiniAccess::Ready,true,keys,false,[&](auto... args){frame.rect(args...);},[&](auto... args){frame.text(args...);});
  check(frame,.94f);
 }
 local.close_immediate();
 MiniGamesMenu online;ModuleState state{};state.host=11;state.epoch=3;state.revision=5;state.supported=module_supported;state.seen=now;
 state.enabled=module_supported;
 const auto no_send=[](ModuleCommand,uint16_t,uint8_t,const std::vector<ModulePoint>&){assert(false&&"layout audit must not send a command");return false;};
 for(const auto self:std::array<uint64_t,2>{11,22}){
  online.close_immediate();online.toggle();
  for(unsigned i=0;i<35;++i){
   DrawFixture frame;MiniGameKeyFrame keys;if(i)keys.hit[0x28]=true;
   online.frame_online(now,MiniAccess::Ready,state,self,true,true,{0,0,0},keys,false,no_send,[&](auto... args){frame.rect(args...);},[&](auto... args){frame.text(args...);});
   assert(frame.has(std::to_string(i+1)+"/35"));check(frame,.94f);
  }
 }
 // Category-jump selection is presentation only, including simultaneous Enter.
 online.close_immediate();online.toggle();
 for(size_t group=0;group<EventsPhone::tabs;++group){
  DrawFixture phone;MiniGameKeyFrame keys;if(group){keys.hit[0x27]=true;keys.hit[0x0d]=true;}
  online.frame_online(now,MiniAccess::Ready,state,11,true,true,{0,0,0},keys,false,no_send,[&](auto... args){phone.rect(args...);},[&](auto... args){phone.text(args...);});
  assert(phone.has(std::to_string(EventsPhone::starts[group]+1)+"/35"));check(phone,.94f);
 }
 online.close_immediate();online.toggle();
 DrawFixture restricted;MiniGameKeyFrame keys;
 online.frame_online(now,MiniAccess::Story,state,11,false,false,{0,0,0},keys,false,no_send,[&](auto... args){restricted.rect(args...);},[&](auto... args){restricted.text(args...);});
 check(restricted,.94f);online.close_immediate();
 MiniGamesMenu pending;pending.toggle();
 unsigned fixture_sends=0;
 auto render_pending=[&](Clock::time_point at,bool select){
  DrawFixture frame;MiniGameKeyFrame input;if(select)input.hit[0x0d]=true;
  state.seen=at;
  pending.frame_online(at,MiniAccess::Ready,state,11,true,true,{0,0,0},input,false,
    [&](ModuleCommand command,uint16_t,uint8_t,const std::vector<ModulePoint>&){
     assert(command==ModuleCommand::Configure);++fixture_sends;return true; // no transport
    },[&](auto... args){frame.rect(args...);},[&](auto... args){frame.text(args...);});
  check(frame,.94f);
  return frame;
 };
 render_pending(now,false);
 const auto waiting=render_pending(now,true);
 assert(waiting.has(czech_ui()?"Nastaveni ceka na potvrzeni serveru":"Configuration pending"));
 const auto unconfirmed=render_pending(now+std::chrono::seconds(2),false);
 assert(unconfirmed.has(czech_ui()?"Nepotvrzeno - zopakuj":"Unconfirmed - retry")&&fixture_sends==1);
 pending.close_immediate();
}
int main(int argc,char** argv){
 assert(argc<=2);
 audit_minigame_draw_bounds();
 const bool cs=czech_ui();
 // Real Menu::frame with no discovery socket; the default target appears
 // on the right and the no-results message appears in the left column.
 Client c;Menu menu;menu.init("127.0.0.1",27890,true,DiscoveryScope::LoopbackOnly);
 menu.toggle();assert(menu.open());
 DrawFixture empty;
 menu.frame(c,Clock::now(),[](int){return false;},[&](auto... a){empty.rect(a...);},[&](auto... a){empty.text(a...);});
 audit_pixel_bounds(empty);
 assert(empty.find_x(cs?"Rychle pripojeni":"Quick connect")>empty.find_x(cs?"Zadne aktualni LAN vysledky":"No current LAN results")+.3f);
 assert(empty.has(cs?"PRIPOJENI":"CONNECTION")&&empty.has(cs?"NEPRIPOJENO":"NOT CONNECTED"));
 assert(empty.has(cs?"F10 ZAVRIT":"F10 CLOSE")&&empty.has("RTT --")&&empty.has(cs?"ENTER  PRIPOJIT":"ENTER  JOIN"));

 // Synthetic display-only rows reproduce the pure production layout at its
 // maximum catalog size. No injectable fixture data enters the controller.
 F10Presentation p{};p.shown=p.home=p.top_level=true;p.openness=1;p.selected=3;
 p.title=cs?"MISTNI SERVERY":"LAN SERVER BROWSER";p.subtitle=cs?"Vysledky posledniho hledani LAN":"LAN discovery results (last scan)";
 p.selected_verb=cs?"ENTER  PRIPOJIT":"ENTER  JOIN";p.status=cs?"NEPRIPOJENO":"NOT CONNECTED";p.stats=cs?"Videno hracu: --   RTT --":"Players seen: --   RTT --";
 std::vector<DisplayRow> rows{{cs?"Rychle pripojeni":"Quick connect","127.0.0.1:27890",1},
  {cs?"Obnovit LAN servery":"Refresh LAN servers",cs?"Prohledat LAN a nastavenou adresu":"Scan LAN and configured address",1},
  {cs?"Zalozit LAN hru":"Host LAN game","127.0.0.1:27890",1}};
 for(unsigned i=0;i<24;++i){
  const bool full=i==1;
  rows.push_back({"127.0.0.1:"+std::to_string(27890+i),std::string(full?"4/4":"2/4")+"   "+std::to_string(11+i)+" ms discovery",full?0:1,full?F10RowTone::Full:F10RowTone::Available});
 }
 DrawFixture sample(argc==2);sample.draw(p,rows);
 audit_pixel_bounds(sample);
 assert(sample.find_x("127.0.0.1:27891")<sample.find_x(cs?"Rychle pripojeni":"Quick connect")-.3f);
 assert(sample.has(cs?"DOSTUPNE":"AVAILABLE")&&sample.has(cs?"PLNO":"FULL")&&sample.has(cs?"1-4 z 24":"1-4 of 24"));
 assert(sample.has(cs?"ENTER  PRIPOJIT":"ENTER  JOIN")&&sample.has(cs?"F10 ZAVRIT":"F10 CLOSE"));
 assert(sample.rectangles>20);
 if(argc==2)sample.save(argv[1]);

 // Scrolling always preserves the three connection controls and footer,
 // including two asynchronous notices in the worst-case crowded frame.
 p.selected=rows.size()-1;p.notice=cs?"Pozadavek odeslan":"Request sent";p.secondary_notice=cs?"Cekam na potvrzeni":"Awaiting confirmation";
 DrawFixture crowded;crowded.draw(p,rows);
 audit_pixel_bounds(crowded);
 assert(crowded.has("127.0.0.1:27913")&&!crowded.has("127.0.0.1:27891"));
 assert(crowded.has(cs?"21-24 z 24":"21-24 of 24")&&crowded.has(cs?"Rychle pripojeni":"Quick connect")&&crowded.has("27/27"));
 assert(crowded.has(cs?"F10 ZAVRIT":"F10 CLOSE")&&crowded.has(p.notice)&&crowded.has(p.secondary_notice));
 assert(crowded.words.size()==F10Layout::text_budget);

 p.selected=4;p.held=true;p.connected=true;p.status=cs?"PRIPOJENO":"CONNECTED";
 p.stats=cs?"Videno hracu: 2   RTT 9 ms":"Players seen: 2   RTT 9 ms";
 rows[0]={cs?"Aktualni LAN relace":"Current LAN session","127.0.0.1:27890",1};
 rows[2]={cs?"Zalozit LAN hru":"Host LAN game",cs?"Pred hostovanim se odpoj":"Disconnect before hosting",0};
 rows[3].tone=F10RowTone::Current;
 for(size_t i=4;i<rows.size();++i){rows[i].tone=F10RowTone::Locked;rows[i].action=0;}
 DrawFixture connected;connected.draw(p,rows);
 audit_pixel_bounds(connected);
 assert(connected.has(cs?"AKTUALNI":"CURRENT")&&connected.has(cs?"NEJDRIV SE ODPOJ":"DISCONNECT FIRST")&&connected.has(cs?"POUZE INFO":"INFO ONLY"));
 assert(connected.has(cs?"Aktualni LAN relace":"Current LAN session")&&connected.has("RTT 9 ms"));
 assert(connected.has(cs?"F10 ZAVRIT":"F10 CLOSE"));
 // A genuine-looking display title can match a translated UI label. The
 // shared F10 renderer must preserve its literal name and the endpoint
 // detail, even with the narrow locked badge and 32-character name.
 rows[3].title="Players";rows[3].detail=std::string("192.168.255.254:65535   /   4/4   1399")+(cs?" ms odezva hledani":" ms discovery");
 rows[4].title=std::string(32,'W');rows[4].detail=std::string("127.0.0.1:37991   /   2/4   1399")+(cs?" ms odezva hledani":" ms discovery");
 DrawFixture named_layout;named_layout.draw(p,rows);audit_pixel_bounds(named_layout);
 assert(named_layout.find_x("Players")<named_layout.find_x(cs?"Aktualni LAN relace":"Current LAN session")&&named_layout.has(std::string(32,'W')));
 assert(named_layout.has(rows[3].detail));
 assert(named_layout.has(rows[4].detail));

 // A long untrusted display string shrinks/ellipsizes before crossing a
 // narrow column or the 128-byte native string buffer; never split UTF-8.
 std::string long_label;
 for(int i=0;i<100;++i)long_label+="\xc3\xa9";
 auto fit=F10Layout::fit(long_label,.30f,.12f);
 assert(fit.value.size()<124&&fit.value.ends_with("...")&&F10Layout::estimate(fit.value,fit.scale)<=.1201f);
 assert((fit.value.size()-3)%2==0);
 p.shown=false;DrawFixture closed;closed.draw(p,rows);assert(closed.words.empty());
 std::cout<<"F10 native layout columns, scroll, lock/full badges, text budget and footer passed\n";
}
