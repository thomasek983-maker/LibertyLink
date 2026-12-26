#include "../game-adapters/liberty-pro-max/llmp_menu.h"
#include <cassert>
#include <cstdio>
#include <thread>
#include <cstdlib>
using namespace llmp_native;
using namespace llmp_chat;
static std::vector<uint8_t> server(Type type,uint64_t id,uint32_t seq,std::string value){
 std::vector<uint8_t>b(header_size+value.size());std::memcpy(b.data(),"LLC1",4);b[4]=1;b[5]=uint8_t(type);b[6]=1;
 put(b.data()+8,8,id);put(b.data()+16,4,seq);put(b.data()+20,2,value.size());
 std::memcpy(b.data()+header_size,value.data(),value.size());return b;
}
static void codec_and_editor(){
 auto now=llmp_chat::Clock::now();
 assert(valid_text("hello")&&valid_text("P\xc5\x99\xc3\xad" "li\xc5\xa1"));
 assert(!valid_text("")&&!valid_text("  ")&&!valid_text("a\n")&&!valid_text("\x7f")&&!valid_text("\xc0\x80")&&!valid_text("\xed\xa0\x80")&&!valid_text("\xe2\x80\xae" "x"));
 assert(!valid_text(std::string(257,'x'))&&valid_text(std::string(256,'x')));
 assert(display("P\xc5\x99\xc3\xad" "li\xc5\xa1 ~r~!")=="Prilis -r-!");
 auto r=make(Type::Register,0x1122334455667788ull);
 assert(r.size()==24&&r[4]==1&&r[5]==1&&r[6]==3&&get(r.data()+8,8)==0x1122334455667788ull);
 assert(make(Type::Chat,1,1,"x").size()==25&&make(Type::Chat,1,0,"x").empty());
 assert(make(Type::Leave,1).size()==24&&make(Type::Register,1,1).empty());
 Session s;auto ack=server(Type::Ack,1,0,std::string(1,'\0'));
 assert(!s.accept(ack.data(),ack.size(),1,now));
 assert(s.registration_due(now));s.register_attempt(now);
 assert(!s.registration_due(now+std::chrono::milliseconds(499)));
 assert(s.registration_due(now+std::chrono::milliseconds(500)));
 assert(!s.accept(ack.data(),ack.size(),2,now));
 auto bad=ack;bad[7]=1;assert(!s.accept(bad.data(),bad.size(),1,now));
 assert(s.accept(ack.data(),ack.size(),1,now)&&s.ready(now));
 assert(!s.registration_due(now+std::chrono::seconds(4))&&s.registration_due(now+std::chrono::seconds(5)));
 assert(!s.ready(now+permit_lifetime));
 auto from=server(Type::Relay,2,2,"hello");
 assert(s.accept(from.data(),from.size(),1,now));
 assert(!s.accept(from.data(),from.size(),1,now));
 auto older=server(Type::Relay,2,1,"earlier");assert(s.accept(older.data(),older.size(),1,now));
 auto echo=server(Type::Relay,1,1,"echo");assert(!s.accept(echo.data(),echo.size(),1,now));
 auto forged=server(Type::Chat,2,3,"x");assert(!s.accept(forged.data(),forged.size(),1,now));
 auto bad_utf8=server(Type::Relay,2,3,"\xf4\x90\x80\x80");assert(!s.accept(bad_utf8.data(),bad_utf8.size(),1,now));
 assert(s.records().size()==2&&s.next_sequence()==1&&s.may_send(now,"test"));
 s.sent(1,1,"test",now);assert(s.next_sequence()==2&&!s.may_send(now,"again")&&s.records().back().local);
 for(uint32_t i=3;i<80;i++){auto many=server(Type::Relay,2,i,std::string(256,'x'));assert(s.accept(many.data(),many.size(),1,now));}
 assert(s.records().size()==max_messages);
 size_t offset=0;auto lines=preview(s.records(),now,offset,[](const Record&){return std::string("peer");});
 assert(lines.size()==5);for(auto& x:lines)assert(x.size()<=66);
 offset=9999;lines=preview(s.records(),now,offset,[](const Record&){return std::string("peer");});assert(lines.size()==5);
 s.expire(now+message_lifetime);assert(s.records().empty());
 s.reset();assert(!s.ready(now)&&s.next_sequence()==1);
 Window w;assert(w.accept(0xfffffffeu,now)&&w.accept(0xffffffffu,now)&&w.accept(1,now)&&!w.accept(0xffffffffu,now));
 Editor e;e.observe(1);assert(e.input(false,false,false,false,true,false)==EditorAction::None&&e.draft=="a");
 e.row=e.letters.size();e.col=2;assert(e.input(false,false,false,true,true,false)==EditorAction::None&&e.draft=="a"); // simultaneous nav+enter cannot send
 assert(e.input(false,false,false,false,true,false)==EditorAction::Send&&e.draft=="a");
 e.sent();assert(e.draft.empty()&&e.input(false,false,false,false,true,false)==EditorAction::None);
 e.draft="secret";e.observe(2);assert(e.draft.empty());
 for(auto row:Editor::letters)assert(row.size()==10);
}
static void integration(unsigned port){
 Client one,two;Menu menu;menu.init("127.0.0.1",port,true,DiscoveryScope::LoopbackOnly);menu.join_configured(one);
 Pose p{100,100,10,0},q{103,100,10,90};
 std::vector<std::string> rendered;
 auto frame=[&](int key){
  const auto now=llmp_chat::Clock::now();
  one.tick(p,now,"127.0.0.1",port);two.tick(q,now,"127.0.0.1",port);
  rendered.clear();menu.frame(one,now,[&](int vk){return vk==key;},
      [](float,float,float,float,unsigned,unsigned,unsigned,unsigned){},
      [&](float,float,const std::string& value,float,unsigned,unsigned,unsigned){rendered.push_back(value);});
  std::this_thread::sleep_for(std::chrono::milliseconds(20));
 };
 auto until=[&](auto predicate){const auto end=llmp_chat::Clock::now()+std::chrono::seconds(4);while(llmp_chat::Clock::now()<end){frame(0);if(predicate())return true;}return false;};
 assert(until([&]{const auto n=llmp_chat::Clock::now();return one.chat_ready(n)&&two.chat_ready(n);}));
 const uint64_t first_id=one.identity();
 frame(0x79);frame(0x27);frame(0x28);frame(0x28);frame(0x0d);frame(0);
 assert(std::find(rendered.begin(),rendered.end(),"LAN CHAT")!=rendered.end());
 // F10 -> chat palette, navigate to h/i. Choosing characters is not Send.
 for(int i=0;i<7;++i)frame(0x27);
 frame(0x0d);frame(0x27);frame(0x0d);
 assert(one.chat_records().empty()&&two.chat_records().empty());
 frame(0x26); // from grid row 0 to actions; col clamps to NEWER=6
 for(int i=0;i<3;++i)frame(0x25);
 frame(0x0d); // explicit SEND cell
 assert(until([&]{return !two.chat_records().empty();}));
 assert(one.chat_records().size()==1&&one.chat_records().back().local&&one.chat_records().back().value=="hi");
 assert(two.chat_records().back().id==first_id&&two.chat_records().back().value=="hi"&&!two.chat_records().back().local);
 assert(two.send_chat("P\xc5\x99\xc3\xad" "li\xc5\xa1",llmp_chat::Clock::now()));
 assert(until([&]{return one.chat_records().size()==2;}));
 assert(one.chat_records().back().value=="P\xc5\x99\xc3\xad" "li\xc5\xa1");
 assert(two.chat_records().size()==2&&two.chat_records().back().local);
 frame(0x79); // close existing modal; game session remains connected
 one.disconnect();assert(one.chat_records().empty());
 assert(until([&]{return one.chat_ready(llmp_chat::Clock::now());}));
 assert(one.identity()!=first_id&&one.chat_records().empty());
 assert(one.send_chat("rejoined",llmp_chat::Clock::now()));
 assert(until([&]{return two.chat_records().size()>=3;}));
 assert(two.chat_records().back().id==one.identity()&&two.chat_records().back().sequence==1);
 std::puts("LLC1 actual native clients: gameplay registration, F10 palette Send, UTF8, local echo, rejoin passed");
}
int main(int argc,char** argv){
 codec_and_editor();
 if(argc==2)integration(unsigned(std::strtoul(argv[1],nullptr,10)));
}
