#pragma once
// SPDX-License-Identifier: GPL-3.0-only
// LLC1 chat is scoped to the existing, connected LLN3 gameplay UDP socket.
// No file persistence, voice, external destinations, or diagnostic output.
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <cstddef>
#include <utility>
#include <cstring>
#include <deque>
#include <string>
#include <string_view>
#include <vector>

namespace llmp_chat {
using Clock=std::chrono::steady_clock;
constexpr size_t header_size=24,max_text=256,max_messages=32,max_senders=16;
constexpr auto message_lifetime=std::chrono::minutes(10);
constexpr auto permit_lifetime=std::chrono::seconds(12);
enum class Type:uint8_t {Register=1,Ack=2,Chat=3,Relay=4,Ping=5,Pong=6,Leave=7};
inline uint64_t get(const uint8_t* p,size_t count){uint64_t v=0;while(count--)v=(v<<8)|*p++;return v;}
inline void put(uint8_t* p,size_t count,uint64_t value){while(count){p[--count]=uint8_t(value);value>>=8;}}

inline bool next_codepoint(std::string_view text,size_t& pos,uint32_t& result){
 if(pos>=text.size())return false;
 const auto lead=uint8_t(text[pos++]);uint32_t value=0,minimum=0;unsigned more=0;
 if(lead<=0x7f){result=lead;return true;}
 if(lead>=0xc2&&lead<=0xdf){value=lead&0x1f;minimum=0x80;more=1;}
 else if(lead>=0xe0&&lead<=0xef){value=lead&0xf;minimum=0x800;more=2;}
 else if(lead>=0xf0&&lead<=0xf4){value=lead&7;minimum=0x10000;more=3;}
 else return false;
 if(more>text.size()-pos)return false;
 while(more--){const uint8_t b=text[pos++];if((b&0xc0)!=0x80)return false;value=(value<<6)|(b&0x3f);}
 if(value<minimum||value>0x10ffff||(value>=0xd800&&value<=0xdfff))return false;
 result=value;return true;
}
inline bool forbidden(uint32_t c){
 return c<0x20||(c>=0x7f&&c<=0x9f)||c==0x061c||c==0x200e||c==0x200f||
        (c>=0x202a&&c<=0x202e)||(c>=0x2066&&c<=0x2069)||c==0xfeff;
}
inline bool valid_text(std::string_view value){
 if(value.empty()||value.size()>max_text)return false;
 size_t pos=0;bool nonspace=false;
 while(pos<value.size()){uint32_t c=0;if(!next_codepoint(value,pos,c)||forbidden(c))return false;if(c!=0x20)nonspace=true;}
 return nonspace;
}
// Native GTA IV script HUD glyphs are not guaranteed to handle arbitrary UTF8
// or literal tilde sequences (~r~, ~n~). Preserve UTF8 in memory/wire, but
// render a safe ASCII preview with Czech diacritics transliterated.
inline std::string display(std::string_view value){
 std::string out;size_t pos=0;
 while(pos<value.size()&&out.size()<max_text){
  uint32_t c=0;if(!next_codepoint(value,pos,c)){out+='?';continue;}
  if(c>=0x20&&c<=0x7e){out+=c=='~'?'-':char(c);continue;}
  switch(c){
   case 0x00e1:out+='a';break;case 0x00c1:out+='A';break;
   case 0x010d:out+='c';break;case 0x010c:out+='C';break;
   case 0x010f:out+='d';break;case 0x010e:out+='D';break;
   case 0x00e9:case 0x011b:out+='e';break;case 0x00c9:case 0x011a:out+='E';break;
   case 0x00ed:out+='i';break;case 0x00cd:out+='I';break;
   case 0x0148:out+='n';break;case 0x0147:out+='N';break;
   case 0x00f3:out+='o';break;case 0x00d3:out+='O';break;
   case 0x0159:out+='r';break;case 0x0158:out+='R';break;
   case 0x0161:out+='s';break;case 0x0160:out+='S';break;
   case 0x0165:out+='t';break;case 0x0164:out+='T';break;
   case 0x00fa:case 0x016f:out+='u';break;case 0x00da:case 0x016e:out+='U';break;
   case 0x00fd:out+='y';break;case 0x00dd:out+='Y';break;
   case 0x017e:out+='z';break;case 0x017d:out+='Z';break;
   default:out+='?';break;
  }
 }
 return out;
}
inline std::vector<uint8_t> make(Type type,uint64_t id,uint32_t seq=0,std::string_view value={}){
 if(!id)return {};
 switch(type){
  case Type::Register:case Type::Leave:case Type::Ping:if(seq||!value.empty())return {};break;
  case Type::Chat:if(!seq||!valid_text(value))return {};break;
  default:return {};
 }
 std::vector<uint8_t> b(header_size+value.size());std::memcpy(b.data(),"LLC1",4);
 b[4]=1;b[5]=uint8_t(type);b[6]=type==Type::Register?3:1;
 put(b.data()+8,8,id);put(b.data()+16,4,seq);put(b.data()+20,2,value.size());
 if(!value.empty())std::memcpy(b.data()+header_size,value.data(),value.size());
 return b;
}
struct Packet {Type type=Type::Register;uint64_t id=0;uint32_t sequence=0;std::string value;};
inline bool parse_server(const uint8_t* b,size_t n,Packet& out){
 if(!b||n<header_size||n>header_size+max_text||std::memcmp(b,"LLC1",4)||b[4]!=1||b[6]!=1||b[7]||b[22]||b[23]||get(b+20,2)!=n-header_size)return false;
 Packet p;p.type=Type(b[5]);p.id=get(b+8,8);p.sequence=uint32_t(get(b+16,4));
 if(!p.id)return false;
 switch(p.type){
 case Type::Ack:if(p.sequence||n!=header_size+1||b[header_size]!=0)return false;break;
 case Type::Pong:if(p.sequence||n!=header_size)return false;break;
 case Type::Relay:
  if(!p.sequence)return false;
  p.value.assign(reinterpret_cast<const char*>(b+header_size),n-header_size);
  if(!valid_text(p.value))return false;break;
 default:return false;
 }
 out=std::move(p);return true;
}
struct Record {uint64_t id=0;uint32_t sequence=0;std::string value;bool local=false;Clock::time_point seen{};};
struct Window{
 uint64_t id=0;uint32_t newest=0,seen_bits=0;Clock::time_point seen{};
 bool accept(uint32_t seq,Clock::time_point now){
  if(!seq)return false;
  if(!newest){newest=seq;seen_bits=1;seen=now;return true;}
  const uint32_t forward=seq-newest;
  if(forward&&forward<0x80000000u){seen_bits=forward>=32?1u:(seen_bits<<forward)|1u;newest=seq;seen=now;return true;}
  const uint32_t age=newest-seq;
  if(age>=32||(seen_bits&(1u<<age)))return false;
  seen_bits|=1u<<age;seen=now;return true;
 }
};
class Session{
 Clock::time_point attempted{},confirmed{},last_send{};
 uint32_t sequence=0;
 std::deque<Record> history;
 std::vector<Window> windows;
 void append(Record value){if(history.size()>=max_messages)history.pop_front();history.push_back(std::move(value));}
 public:
 void reset(){*this=Session{};}
 void expire(Clock::time_point now){
  while(!history.empty()&&now>=history.front().seen&&now-history.front().seen>=message_lifetime)history.pop_front();
  windows.erase(std::remove_if(windows.begin(),windows.end(),[&](const Window& w){return now>=w.seen&&now-w.seen>=message_lifetime;}),windows.end());
 }
 bool ready(Clock::time_point now)const{return confirmed!=Clock::time_point{}&&now>=confirmed&&now-confirmed<permit_lifetime;}
 bool ever_registered()const{return confirmed!=Clock::time_point{};}
 bool registration_due(Clock::time_point now)const{
  return attempted==Clock::time_point{}||now<attempted||now-attempted>=(ready(now)?std::chrono::milliseconds(5000):std::chrono::milliseconds(500));
 }
 void register_attempt(Clock::time_point now){attempted=now;}
 bool accept(const uint8_t* b,size_t n,uint64_t own,Clock::time_point now){
  Packet p;if(!own||!parse_server(b,n,p))return false;
  if(p.type==Type::Ack){
   if(p.id!=own||attempted==Clock::time_point{}||now<attempted||now-attempted>std::chrono::seconds(3))return false;
   confirmed=now;return true;
  }
  if(p.type!=Type::Relay||p.id==own||!ready(now))return false;
  expire(now);
  auto it=std::find_if(windows.begin(),windows.end(),[&](const Window& w){return w.id==p.id;});
  if(it==windows.end()){
   if(windows.size()>=max_senders)windows.erase(std::min_element(windows.begin(),windows.end(),[](const Window& a,const Window& z){return a.seen<z.seen;}));
   windows.push_back({p.id,0,0,now});it=windows.end()-1;
  }
  if(!it->accept(p.sequence,now))return false;
  append({p.id,p.sequence,std::move(p.value),false,now});return true;
 }
 uint32_t next_sequence()const{return sequence+1?sequence+1:1;}
 bool may_send(Clock::time_point now,std::string_view value)const{
  return ready(now)&&valid_text(value)&&(last_send==Clock::time_point{}||(now>=last_send&&now-last_send>=std::chrono::milliseconds(500)));
 }
 void sent(uint64_t own,uint32_t seq,std::string value,Clock::time_point now){
  // Note only the local UDP send, not a delivery/echo from the relay.
  sequence=seq;last_send=now;expire(now);append({own,seq,std::move(value),true,now});
 }
 const std::deque<Record>& records()const{return history;}
};

// Character palette uses only the existing multiplayer menu navigation keys.
// Ordinary letter/movement keys are never captured or used to send a message.
// The SEND cell is explicit; entering a letter or opening the page cannot send.
enum class EditorAction {None,Send,Close};
struct Editor {
 static constexpr std::array<std::string_view,6> letters={"abcdefghij","klmnopqrst","uvwxyz0123","456789 .,!","?'-_@#:/()","[]+=*&%$;\""};
 std::string draft;bool upper=false;size_t row=0,col=0,older=0;uint64_t identity=0;
 void clear(){draft.clear();upper=false;row=col=older=0;identity=0;}
 void observe(uint64_t id){if(identity!=id){clear();identity=id;}}
 char letter(size_t r,size_t c)const{char ch=letters[r][c];return upper&&ch>='a'&&ch<='z'?char(ch-'a'+'A'):ch;}
 size_t columns()const{return row<letters.size()?10u:7u;}
 EditorAction input(bool up,bool down,bool left,bool right,bool enter,bool back){
  if(back){if(!draft.empty())draft.pop_back();else{clear();return EditorAction::Close;}return EditorAction::None;}
  if(up)row=(row+letters.size())%(letters.size()+1);
  if(down)row=(row+1)%(letters.size()+1);
  col=std::min(col,columns()-1);
  if(left)col=(col+columns()-1)%columns();
  if(right)col=(col+1)%columns();
  if(!enter||up||down||left||right)return EditorAction::None;
  if(row<letters.size()){if(draft.size()<max_text)draft+=letter(row,col);return EditorAction::None;}
  switch(col){
   case 0:upper=!upper;break;
   case 1:if(!draft.empty())draft.pop_back();break;
   case 2:draft.clear();break;
   case 3:if(valid_text(draft))return EditorAction::Send;break;
   case 4:clear();return EditorAction::Close;
   case 5:older=std::min<size_t>(older+5,max_messages*10);break;
   case 6:older=older>=5?older-5:0;break;
  }
  return EditorAction::None;
 }
 void sent(){draft.clear();older=0;}
 std::string line(size_t r)const{
  std::string result;
  for(size_t c=0;c<10;++c){if(c)result+="   ";const char ch=letter(r,c);const std::string name=ch==' '?"SP":std::string(1,ch);if(row==r&&col==c)result+="["+name+"]";else result+=name;}
  return result;
 }
 std::string controls(bool cs)const{
  const char* labels_en[]={upper?"lower":"CAPS","DEL","CLEAR","SEND","BACK","OLDER","NEWER"};
  const char* labels_cs[]={upper?"male":"VELKA","SMAZ","VYMAZ","ODESLAT","ZPET","STARSI","NOVEJSI"};
  std::string result;for(size_t c=0;c<7;++c){if(c)result+="   ";const std::string label=cs?labels_cs[c]:labels_en[c];if(row==letters.size()&&col==c)result+="["+label+"]";else result+=label;}return result;
 }
};
template<class Name> std::vector<std::string> preview(const std::deque<Record>& records,Clock::time_point now,size_t& older,Name name,size_t count=5,size_t width=66){
 std::vector<std::string> text;
 width=std::max<size_t>(24,std::min<size_t>(width,100));
 for(const auto& r:records){
  if(now<r.seen||now-r.seen>=message_lifetime)continue;
  std::string prefix=display(name(r));if(prefix.size()>24)prefix.resize(24);prefix+=": ";
  const auto raw=display(r.value);const size_t chunk=std::max<size_t>(1,width-prefix.size());
  for(size_t pos=0;pos<raw.size();pos+=chunk)text.push_back(prefix+raw.substr(pos,chunk));
 }
 older=std::min(older,text.size()>count?text.size()-count:0);
 const size_t end=text.size()-older,begin=end>count?end-count:0;
 return {text.begin()+static_cast<std::ptrdiff_t>(begin),text.begin()+static_cast<std::ptrdiff_t>(end)};
}
}
