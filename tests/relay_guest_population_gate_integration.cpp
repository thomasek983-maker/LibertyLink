// SPDX-License-Identifier: GPL-3.0-only
// Domi #8107854193 over real sockets: actual C++ host and guest, actual Go
// relay, a fault proxy in front of the guest. A 13-entity host scene (10 people,
// 3 cars) may stop the guest's own population only while every one of them is
// shown and no newer cut is missing.
#include "../game-adapters/liberty-pro-max/llmp_host_world.h"
#undef NDEBUG
#include <arpa/inet.h>
#include <atomic>
#include <cassert>
#include <cstdio>
#include <map>
#include <netinet/in.h>
#include <sys/socket.h>
#include <thread>
#include <unistd.h>
using namespace llmp_native;
int main(int argc,char** argv){if(argc!=2)return 2;const unsigned port=unsigned(std::strtoul(argv[1],nullptr,10));if(!port||port==27890||port==27891||port>65535)return 2;
 const int front=socket(AF_INET,SOCK_DGRAM,0),back=socket(AF_INET,SOCK_DGRAM,0);assert(front>=0&&back>=0);
 sockaddr_in any{};any.sin_family=AF_INET;any.sin_addr.s_addr=htonl(INADDR_LOOPBACK);
 assert(bind(front,reinterpret_cast<sockaddr*>(&any),sizeof(any))==0);assert(bind(back,reinterpret_cast<sockaddr*>(&any),sizeof(any))==0);
 socklen_t len=sizeof(any);sockaddr_in f{};assert(getsockname(front,reinterpret_cast<sockaddr*>(&f),&len)==0);const unsigned proxy_port=ntohs(f.sin_port);
 sockaddr_in relay{};relay.sin_family=AF_INET;relay.sin_port=htons(uint16_t(port));relay.sin_addr.s_addr=htonl(INADDR_LOOPBACK);
 timeval tv{0,20000};setsockopt(front,SOL_SOCKET,SO_RCVTIMEO,&tv,sizeof(tv));setsockopt(back,SOL_SOCKET,SO_RCVTIMEO,&tv,sizeof(tv));
 std::atomic<bool> run=true,drop_snapshots=false;std::atomic<unsigned> dropped=0;sockaddr_in guest_addr{};std::atomic<bool> known=false;
 std::thread up([&]{uint8_t b[1500];while(run){sockaddr_in from{};socklen_t l=sizeof(from);const auto n=recvfrom(front,b,sizeof(b),0,reinterpret_cast<sockaddr*>(&from),&l);
  if(n>0){guest_addr=from;known=true;sendto(back,b,size_t(n),0,reinterpret_cast<sockaddr*>(&relay),sizeof(relay));}}});
 std::thread down([&]{uint8_t b[1500];while(run){const auto n=recvfrom(back,b,sizeof(b),0,nullptr,nullptr);
  if(n<=0||!known)continue;
  if(drop_snapshots&&n>=8&&!std::memcmp(b,"LLW1SNAP",8)){++dropped;continue;}
  sendto(front,b,size_t(n),0,reinterpret_cast<sockaddr*>(const_cast<sockaddr_in*>(&guest_addr)),sizeof(guest_addr));}});
 for(const char* name:{"LLMP_SYNC_MOVING_TRAFFIC","LLMP_SYNC_MOVING_TRAFFIC_VISUAL_TEST"})setenv(name,"1",1);
 Client host,guest;Pose hp{100,100,5,0},gp{110,100,5,0};HostWorldPublisher pub;GuestPopulation population;std::vector<float> density;
 const uint32_t futo=model_hash("futo");std::map<uint32_t,Pose> peds,cars;
 for(uint32_t i=0;i<10;++i)peds[(i+1)<<8|1]={100.f+float(i)*3,110,5,0};for(uint32_t i=0;i<3;++i)cars[(i+1)<<8|1]={100.f+float(i)*8,90,5,0};
 uint16_t scope=host_world_all;size_t shown_limit=0;bool region=true;
 auto pool=[](const std::map<uint32_t,Pose>& m){return [&m]{EntityPoolCut c;c.failure=PoolFailure::None;for(const auto& x:m)c.handles.push_back(x.first);return c;};};
 const std::vector<uint32_t>* traffic=nullptr;std::map<uint32_t,std::pair<uint32_t,uint32_t>> driver_of; // car -> ped handle, model
 std::map<uint32_t,std::optional<std::vector<SeatRead>>> riders_of;
 auto read=[&](uint8_t kind,uint32_t h,WorldEntity& e){if(traffic&&kind==WorldPed)return HostRead::Excluded;const Pose p=kind==WorldPed?peds.at(h):cars.at(h);e.model=kind==WorldPed?0x22222222u:futo;e.x=p.x;e.y=p.y;e.z=p.z;e.flags=kind==WorldPed?world_host_visual_ped:0;if(traffic&&kind==WorldVehicle){e.model=traffic->at((h>>8)-1);e.flags=world_host_moving_vehicle;const auto d=driver_of.find(h);if(d!=driver_of.end())pub.driver(h,d->second.first,d->second.second);const auto r=riders_of.find(h);if(r!=riders_of.end())pub.passengers(h,r->second);}return HostRead::Eligible;};
 bool want=false;
 auto frame=[&](Clock::time_point now){host.tick(hp,now,"127.0.0.1",port);host.send_story_sample(false,now);guest.tick(gp,now,"127.0.0.1",proxy_port);guest.send_story_sample(false,now);
  pub.publish(host,hp,scope,now,pool(peds),pool(cars),read,[](uint8_t,const EntityPoolCut&){return true;});
  GuestPopulationProof p{};p.guest=p.playable=p.wanted_clear=p.host_fresh=true;p.own=gp;p.cover=guest.host_world_coverage(now);
  if(!region&&p.cover)p.cover->region={};
  for(const auto& e:guest.world_entities)if(e.owner==host.identity()&&e.op!=WorldDespawn&&(e.kind==WorldPed||e.kind==WorldVehicle)&&p.proven.size()<shown_limit)p.proven.push_back(e);
  want=population.wanted(p,now);population.finish(want,now,[&](float d){density.push_back(d);return true;});};
 auto until=[&](auto predicate,int ms){const auto end=Clock::now()+std::chrono::milliseconds(ms);while(Clock::now()<end){const auto now=Clock::now();frame(now);if(predicate(now))return true;std::this_thread::sleep_for(std::chrono::milliseconds(10));}return false;};
 {const auto end=Clock::now()+std::chrono::seconds(8);bool ok=false;while(Clock::now()<end&&!ok){const auto now=Clock::now();host.tick(hp,now,"127.0.0.1",port);host.send_story_sample(false,now);ok=host.connected(now)&&host.story(now).id==host.identity()&&host.host_world_status(now).incarnation;std::this_thread::sleep_for(std::chrono::milliseconds(20));}assert(ok);}
 // The whole cut has arrived, with its region...
 assert(until([&](auto now){const auto c=guest.host_world_coverage(now);return c&&c->records.size()==13&&c->region.radius>100;},8000));
 // ...but only one of thirteen is on screen: the guest's own world stays.
 shown_limit=1;assert(!until([&](auto){return want;},1500)&&density.empty());
 shown_limit=12;assert(!until([&](auto){return want;},800)&&density.empty());
 shown_limit=99;assert(until([&](auto){return want&&population.thinned();},2000)&&density==std::vector<float>{0.f});
 // Steady: 1.5 s without a single restore although cuts and polls interleave.
 {const auto n=density.size();assert(!until([&](auto){return !want;},1500)&&density.size()==n);}
 // The host moves its scene; snapshots to the guest are lost, status still
 // flows. Old complete membership is no longer the newest cut.
 for(auto& p:peds)p.second.y+=20;drop_snapshots=true;const auto lost=Clock::now();
 assert(until([&](auto){return !want&&!population.thinned();},3000));
 const auto took=std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now()-lost).count();assert(took<1300&&density.back()==1.f);
 assert(!until([&](auto){return want;},1200)); // and stays restored
 drop_snapshots=false;assert(until([&](auto){return want;},4000));
 // Only people observed, or the guest outside the covered region: restored.
 scope=host_world_peds;assert(until([&](auto){return !want&&!population.thinned();},3000));assert(!until([&](auto){return want;},800));
 scope=host_world_all;assert(until([&](auto){return want;},4000));
 gp.x=170;assert(until([&](auto){return !want&&!population.thinned();},3000));gp.x=110;assert(until([&](auto){return want;},4000));
 region=false;assert(until([&](auto){return !want&&!population.thinned();},3000)); // no region, as from an older relay
 // LLV2: a named car reaches the other peer; its number changes with the car.
 hp.car=car_id(model_hash("sabregt"));hp.vehicle=41;
 auto named=[&](uint32_t v){return until([&](auto){for(const auto& r:guest.peers)if(r.id==host.identity())return r.goal.car==hp.car&&r.goal.vehicle==v;return false;},3000);};
 assert(named(41));hp.vehicle=42;assert(named(42));
 // A city street through the actual relay: every civilian model as moving
 // traffic. One refused model would refuse the host's whole world.
 hp.car=0;hp.vehicle=0;hp.x=100;cars.clear();peds.clear();scope=host_world_all;
 std::vector<uint32_t> models;for(const char* name:{"admiral","airtug","banshee","benson","biff","blista","bobcat","boxville","buccaneer","burrito","bus","cabby","cavalcade","cognoscenti","comet","coquette","dilettante","dukes","emperor","esperanto","faction","feltzer","feroci","flatbed","forklift","fortune","futo","fxt","habanero","hakumai","huntley","infernus","ingot","intruder","landstalker","lokus","manana","marbella","merit","minivan","moonbeam","mrtasty","mule","oracle","packer","patriot","perennial","peyote","phantom","pinnacle","pmp600","pony","premier","pres","primo","rancher","rebla","ripley","romero","ruiner","sabre","sabregt","schafter","sentinel","solair","speedo","stalion","steed","stockade","stratum","stretch","sultan","supergt","taxi","taxi2","trash","turismo","uranus","vigero","vincent","virgo","voodoo","washington","willard","yankee","faggio","hellfury","nrg900","pcj","sanchez","police","police2","ambulance","firetruk","noose"})models.push_back(model_hash(name));
 for(uint32_t i=0;i<models.size();++i)cars[(i+1)<<8|1]={60.f+float(i%10)*8,60.f+float(i/10)*8,5,0};
 assert(host.relay_shares_emergency_vehicles(Clock::now()));traffic=&models;assert(until([&](auto now){const auto c=guest.host_world_coverage(now);return c&&c->records.size()==models.size();},6000));
 const auto street=guest.host_world_coverage(Clock::now());assert(street);for(const auto& e:street->records)assert(moving_traffic_record(e));
 // Who drives them: every guest car gets the host's own person, two packets
 // long, and exactly the one car whose driver changed gets another.
 for(const auto& x:cars)if((x.first>>8)%10){auto& d=driver_of[x.first];d={0x900000u|x.first,0x10000u+x.first};peds[d.first]=x.second;}
 // Seated host peds are in the witnessed source pool, but not foot replicas.
 // Validate every exact same-cut vehicle, including the deliberately unknown ones.
 auto roster_matches=[&](auto now){const auto c=guest.host_world_coverage(now);if(!c||c->records.size()!=models.size())return false;
  size_t missing=0;for(const auto& e:c->records){const auto model=std::find(models.begin(),models.end(),e.model);if(model==models.end())return false;
   const uint32_t h=(uint32_t(model-models.begin()+1)<<8)|1;const auto expected=driver_of.find(h);const auto actual=guest.host_seat(e.id,0,now);
   if(expected==driver_of.end()){if(actual)return false;++missing;}else if(!actual||!actual->serial||actual->model!=expected->second.second)return false;}
  return missing==models.size()-driver_of.size();};
 auto drivers=[&](auto now){std::map<uint64_t,HostSeat> m;const auto c=guest.host_world_coverage(now);if(c)for(const auto& e:c->records)if(const auto d=guest.host_seat(e.id,0,now))m[e.id]=*d;return m;};
 std::map<uint64_t,HostSeat> first;
 assert(until([&](auto now){first=drivers(now);return first.size()==driver_of.size()&&roster_matches(now);},5000));
 {std::map<uint32_t,int> people;for(const auto& d:first)if(d.second.serial){++people[d.second.serial];assert(d.second.model>0x10000u);}assert(people.size()==driver_of.size());}
 peds.erase(driver_of.begin()->second.first);driver_of.begin()->second={0xA00001u,0x77777u};peds[driver_of.begin()->second.first]=cars.at(driver_of.begin()->first);
 assert(until([&](auto now){const auto next=drivers(now);if(next.size()!=first.size()||!roster_matches(now))return false;int changed=0;bool right=false;for(const auto& d:next)if(!(d.second==first.at(d.first))){++changed;right=d.second.model==0x77777u;}return changed==1&&right;},5000));
 assert(!guest.host_seat(123456,0));
 // Passengers, over 200 of them besides the drivers: beyond one packet and one half of
 // the list. Named, withheld, unread and empty seats stay four different things.
 using St=SeatRead::State;const uint32_t odd=cars.begin()->first,blind=std::next(cars.begin())->first,gone=std::next(cars.begin(),2)->first;
 size_t expected=0;
 for(const auto& x:cars){std::vector<SeatRead> v;const uint8_t taken=x.first==odd||x.first==gone||(x.first>>8)%2?3:2;if(x.first!=odd&&x.first!=blind)expected+=taken;for(uint8_t seat=1;seat<=taken;++seat){const uint32_t ped=0xB00000u+(x.first>>8)*0x1000u+seat*0x100u+1;v.push_back({seat,St::Person,ped,0x20000u+x.first+seat});peds[ped]={};}riders_of[x.first]=v;}
 riders_of[odd]=std::vector<SeatRead>{{1,St::Withheld,0,0},{2,St::Unknown,0,0},{3,St::Person,0xB00000u+(odd>>8)*0x1000u+0x301u,0x20000u+odd+3}};
 riders_of[blind]=std::nullopt;peds.erase(0xB00000u+(gone>>8)*0x1000u+0x101u); // read, but no longer in the settled pool
 auto where=[&](auto now,uint32_t h)->uint64_t{const auto c=guest.host_world_coverage(now);if(c)for(const auto& e:c->records)if(e.x==cars.at(h).x&&e.y==cars.at(h).y)return e.id;return 0;};
 // The subsequent roster assertions must use the exact complete accepted cut.
 // Another tick can correctly invalidate it with a newer status before its bound snapshot.
 Clock::time_point accepted_passengers{};
 assert(until([&](auto now){std::map<uint32_t,int> people;size_t named=0;const auto c=guest.host_world_coverage(now);if(!c||c->records.size()!=cars.size())return false;
  for(const auto& e:c->records)for(uint8_t seat=1;seat<=3;++seat)if(const auto r=guest.host_passenger(e.id,seat,now);r&&r->serial){++named;++people[r->serial];}
  const bool accepted=named==expected-1+1&&people.size()==named;if(accepted)accepted_passengers=now;return accepted;},6000));
 {const auto now=accepted_passengers;assert(now!=Clock::time_point{});const auto o=where(now,odd),b=where(now,blind),g=where(now,gone);assert(o&&b&&g);
  const auto held=guest.host_passenger(o,1,now);assert(held&&!held->serial&&held->state==host_seat_withheld);assert(!guest.host_passenger(o,2,now));
  const auto third=guest.host_passenger(o,3,now);assert(third&&third->model==0x20000u+odd+3);
  const auto fourth=guest.host_passenger(o,4,now);assert(fourth&&!fourth->serial&&fourth->state==host_seat_person); // proven empty
  for(uint8_t seat=1;seat<=8;++seat)assert(!guest.host_passenger(b,seat,now));assert(!guest.host_passenger(g,1,now)&&guest.host_passenger(g,2,now)->serial);}
 // More people than the list holds: the farthest vehicles become unknown,
 // never empty, and every driver is still there.
 for(const auto& x:cars){std::vector<SeatRead> v;for(uint8_t seat=1;seat<=8;++seat){const uint32_t ped=0x4000000u+(x.first>>8)*0x1000u+seat*0x100u+1;v.push_back({seat,St::Person,ped,0x20000u+x.first+seat});peds[ped]={};}riders_of[x.first]=v;}
 // The old fixture accidentally retained dummy peds from the first rider
 // generation when replacing every rider with its second-generation ID.
 // That impossible 1083-person complete mock cut exceeds the actual pool
 // reader's 1024 slots. Require explicit refusal and no upload first; then
 // simulate retiring the replaced occupants, preserving the 86 actual
 // driver IDs and 95*8 current riders. 846 live peds still deliberately
 // overflow the seat WIRE roster, which is the purpose of this test.
 assert(peds.size()==1083&&peds.size()>EntityPoolReader::slot_limit());
 const auto impossible_upload=host.host_world_upload_sequence();
 assert(until([&](auto){const auto& stats=pub.stats();return stats.last==HostCut::PoolRefused&&stats.pool==PoolFailure::Header&&stats.kind==WorldPed;},1200));
 assert(host.host_world_upload_sequence()==impossible_upload);
 peds.clear();
 for(const auto& [h,d]:driver_of)peds[d.first]=cars.at(h);
 for(const auto& [h,v]:riders_of){assert(v&&v->size()==8);for(const auto& r:*v){assert(r.ped&&r.state==St::Person);peds[r.ped]=cars.at(h);}}
 assert(peds.size()==846&&peds.size()<=EntityPoolReader::slot_limit());
 std::puts("Impossible 1083-ped mock cut refused/no upload; 846 live peds retain real seat-wire overflow test");
 assert(until([&](auto now){size_t full=0,unknown=0,drivers_seen=0;const auto c=guest.host_world_coverage(now);if(!c||c->records.size()!=cars.size())return false;
  for(const auto& e:c->records){const auto d=guest.host_seat(e.id,0,now);drivers_seen+=d&&d->serial;const auto p=guest.host_passenger(e.id,8,now);if(!p)++unknown;else if(p->serial)++full;else return false;}
  return drivers_seen==driver_of.size()&&full+unknown==cars.size()&&full>=30&&unknown>=30;},6000));
 run=false;up.join();down.join();close(front);close(back);
 std::printf("Own population yields only to the complete newest host scene; restored %lld ms after loss; named cars PASS\n",static_cast<long long>(took));
}
