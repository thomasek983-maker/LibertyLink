// Standalone synthetic child only. Reuse tested CIP1 peer identity/I/O helpers.
#define main cip1_test_original_main
#include "macos_community_pipe_child.cpp"
#undef main
#include "../game-adapters/liberty-pro-max/llmp_community_profile.h"
#include "../game-adapters/liberty-pro-max/llmp_community_frame.h"
#include <atomic>
#include <thread>

namespace lc=llmp_community;
static void require(bool p){if(!p)std::abort();}
static bool wait_stage(std::atomic<int>& state,int target){
    const auto until=lc::Clock::now()+std::chrono::seconds(15);
    while(state.load()<target&&lc::Clock::now()<until){if(state.load()<0)return false;std::this_thread::sleep_for(std::chrono::milliseconds(1));}
    return state.load()>=target;
}
static bool exchange(int fd,lc::FrameMailbox& m,const lc::Capture& c,lc::Snapshot& snapshot){
    const auto until=clock_type::now()+std::chrono::seconds(12);
    std::array<bytes,13> p{};p[0]='P';put(p.data()+1,std::bit_cast<uint32_t>(c.position.x));put(p.data()+5,std::bit_cast<uint32_t>(c.position.y));put(p.data()+9,std::bit_cast<uint32_t>(c.position.z));
    // Last possible authorization check before bounded write; no game-frame I/O.
    if(!m.can_send(c,lc::Clock::now())||!exact(fd,p.data(),p.size(),true,until))return false;
    std::array<bytes,53> s{};
    if(!exact(fd,s.data(),2,false,until)||s[0]!='S'||s[1]>3|| (s[1]&&!exact(fd,s.data()+2,s[1]*17,false,until)))return false;
    snapshot={};snapshot.count=s[1];
    for(size_t i=0;i<snapshot.count;++i){const auto* row=s.data()+2+i*17;snapshot.rows[i]={row[0],word(row+1),{std::bit_cast<float>(word(row+5)),std::bit_cast<float>(word(row+9)),std::bit_cast<float>(word(row+13))}};}
    return lc::valid_snapshot(snapshot);
}
static bool stable(lc::FrameMailbox& m,lc::Position position){
    for(unsigned i=0;i<120;++i)if(m.frame(position,lc::Clock::now()))return false;
    return m.frame(position,lc::Clock::now());
}
int main(int argc,char** argv){
    // Exact Tom PR17 early native probe; no game startup code exists in this binary.
    const auto start=lc::startup(argc,argv);
    if(start==lc::Startup::ProbePassed)return 0;
    if(start==lc::Startup::Refused)return 22;
    // Only the explicit standalone IPC fixture branch may continue.
    if(argc!=4||std::string_view(argv[3])!="mailbox")return 23;
    const pid_t parent=pid_t(std::strtol(argv[2],nullptr,10));if(parent!=getppid())return 24;
    const int fd=connect_peer(argv[1],parent);if(fd<0)return 25;
    auto until=clock_type::now()+std::chrono::seconds(3);std::array<bytes,4>tag{};
    if(!exact(fd,tag.data(),tag.size(),false,until)||tag!=std::array<bytes,4>{'C','I','P','1'}){close(fd);return 26;}
    lc::FrameMailbox m;std::atomic<int> stage{0};
    // Simulated frame thread is main; only this dedicated worker owns IPC/generation.
    std::thread worker([&]{
        require(m.begin(1));stage=1;require(wait_stage(stage,2));
        auto first=m.take(lc::Clock::now());require(bool(first));
        lc::Snapshot response;require(exchange(fd,m,*first,response));
        require(response.count==1&&response.rows[0].position.x==1.f);stage=3;
        require(wait_stage(stage,4));require(!m.can_send(*first,lc::Clock::now()));
        require(!m.publish(*first,response,lc::Clock::now()));m.end();
        require(!m.begin(1));require(!m.take(lc::Clock::now()));require(m.begin(2));stage=5;
        require(wait_stage(stage,6));auto second=m.take(lc::Clock::now());require(bool(second));
        require(second->generation==2&&!m.can_send(*first,lc::Clock::now()));
        require(exchange(fd,m,*second,response));require(response.count==1&&response.rows[0].position.y==2.f);
        require(m.publish(*second,response,lc::Clock::now()));stage=7;
        require(wait_stage(stage,8));m.end();require(!m.can_send(*second,lc::Clock::now()));
        require(!m.publish(*second,response,lc::Clock::now()));require(!m.admitted());
        bytes q='Q';require(exact(fd,&q,1,true,clock_type::now()+std::chrono::seconds(2)));stage=9;
    });
    require(wait_stage(stage,1));require(stable(m,{4,5,6}));stage=2;
    require(wait_stage(stage,3));m.suspend();require(!m.peers(lc::Clock::now()));stage=4;
    require(wait_stage(stage,5));require(!m.peers(lc::Clock::now()));require(stable(m,{7,8,9}));stage=6;
    require(wait_stage(stage,7));auto peers=m.peers(lc::Clock::now());require(bool(peers)&&peers->count==1&&peers->rows[0].position.z==3.f);
    m.suspend();require(!m.peers(lc::Clock::now()));stage=8;
    require(wait_stage(stage,9));worker.join();close(fd);return 0;
}
