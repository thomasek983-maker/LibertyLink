// SPDX-License-Identifier: GPL-3.0-only
// NO GAME. A child process uses an inherited one-use socketpair end owned by
// the disposable launcher harness. Reuse the repository's existing CIP1/CIP2
// codec, not a second production Mac/launcher protocol.
#include "../game-adapters/liberty-pro-max/llmp_community_mailbox_pump.h"
#include "../game-client/community_pipe_client.h"
#include <cerrno>
#include <cstdlib>
#include <fcntl.h>
#include <iostream>
#include <poll.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <thread>
#include <unistd.h>

using namespace llmp_community;
using namespace std::chrono_literals;

class TestChannel {
    int fd_=-1;
    bool admitted_=false,generation_=false;
    llct1::PeerKey self_{};
    static PeerKey translate(const llct1::PeerKey& key){return {key.epoch,key.generation};}
    bool bad_event(short event)const noexcept {return (event&(POLLHUP|POLLERR|POLLNVAL))!=0;}
    template<class Allowed> bool exact(uint8_t* bytes,size_t length,bool writing,
                                       Clock::time_point deadline,const Allowed& allowed) {
        while(length){
            if(!allowed()||Clock::now()>=deadline)return false;
            const auto remain=std::chrono::duration_cast<std::chrono::milliseconds>(deadline-Clock::now()).count();
            pollfd p{fd_,static_cast<short>(writing?POLLOUT:POLLIN),0};
            const auto n=poll(&p,1,static_cast<int>(std::clamp<int64_t>(remain,1,25)));
            if(n<0){if(errno==EINTR)continue;return false;}
            if(n==0)continue;
            if(bad_event(p.revents)||!allowed())return false;
#if defined(MSG_NOSIGNAL)
            constexpr int flags=MSG_NOSIGNAL;
#else
            constexpr int flags=0; // SO_NOSIGPIPE on Apple is set during adopt()
#endif
            const auto count=writing?send(fd_,bytes,length,flags):recv(fd_,bytes,length,0);
            if(count<0&&(errno==EAGAIN||errno==EWOULDBLOCK||errno==EINTR))continue;
            if(count<=0||size_t(count)>length)return false;
            bytes+=count;length-=size_t(count);
        }
        return allowed();
    }
public:
    std::atomic<unsigned> sent{0};
    ~TestChannel(){close();}
    bool adopt(int inherited,pid_t expected_launcher,bool generation){
        if(fd_!=-1||inherited<3||expected_launcher<=1||expected_launcher!=getppid())return false;
        fd_=inherited;generation_=generation;
        int type=0;socklen_t type_size=sizeof(type);
        sockaddr_storage peer{};socklen_t peer_size=sizeof(peer);
        if(getsockopt(fd_,SOL_SOCKET,SO_TYPE,&type,&type_size)!=0||type!=SOCK_STREAM||
           getpeername(fd_,reinterpret_cast<sockaddr*>(&peer),&peer_size)!=0||
           peer.ss_family!=AF_UNIX)return false;
#if defined(__APPLE__)
        uid_t peer_uid=0;gid_t peer_gid=0;
        if(getpeereid(fd_,&peer_uid,&peer_gid)!=0||peer_uid!=getuid())return false;
        const int yes=1;
        if(setsockopt(fd_,SOL_SOCKET,SO_NOSIGPIPE,&yes,sizeof(yes))!=0)return false;
#elif defined(__linux__)
        ucred credentials{};socklen_t size=sizeof(credentials);
        if(getsockopt(fd_,SOL_SOCKET,SO_PEERCRED,&credentials,&size)!=0||
           credentials.uid!=getuid()||credentials.pid!=expected_launcher)return false;
#else
        return false;
#endif
        const int flags=fcntl(fd_,F_GETFL);
        if(flags<0||fcntl(fd_,F_SETFL,flags|O_NONBLOCK)<0||fcntl(fd_,F_SETFD,FD_CLOEXEC)<0)return false;
        std::array<uint8_t,4> tag{};
        if(!exact(tag.data(),tag.size(),false,Clock::now()+2s,[]{return true;})||
           tag!=std::array<uint8_t,4>{'C','I','P',static_cast<uint8_t>(generation_?'2':'1')})return false;
        if(generation_){
            std::array<uint8_t,24> key{};
            if(!exact(key.data(),key.size(),false,Clock::now()+2s,[]{return true;}))return false;
            self_=llct1::decode_key(key.data());
            if(!self_.valid())return false;
        }
        admitted_=true;return true;
    }
    PeerKey self()const noexcept{return translate(self_);}
    bool authorized()const noexcept {
        if(!admitted_||fd_<0)return false;
        pollfd p{fd_,0,0};
        const auto n=poll(&p,1,0);
        return (n>=0&&!bad_event(p.revents));
    }
    template<class Alive> bool idle_until(Clock::time_point deadline,const Alive& alive) {
        while(alive()&&Clock::now()<deadline){
            // During an idle interval any incoming data is unsolicited.
            pollfd p{fd_,POLLIN,0};
            const auto remain=std::chrono::duration_cast<std::chrono::milliseconds>(deadline-Clock::now()).count();
            const auto n=poll(&p,1,static_cast<int>(std::clamp<int64_t>(remain,1,25)));
            if(n<0){if(errno==EINTR)continue;return false;}
            if(n>0)return false;
        }
        return alive();
    }
    template<class MaySend,class MayReceive>
    std::optional<Snapshot> exchange(Position p,Clock::time_point deadline,
                                      const MaySend& maySend,const MayReceive& mayReceive) {
        std::array<uint8_t,13> message{};
        std::array<uint8_t,122> response{};
        if(!llct1::encode_pose({p.x,p.y,p.z},message)||
           !exact(message.data(),message.size(),true,deadline,maySend))return {};
        sent.fetch_add(1);
        if(!exact(response.data(),2,false,deadline,mayReceive)||
           response[0]!=(generation_?'T':'S')||response[1]>3)return {};
        const auto size=(generation_?40u:17u)*response[1];
        if(size&&!exact(response.data()+2,size,false,deadline,mayReceive))return {};
        llct1::Snapshot decoded{};
        auto bytes=std::span<const uint8_t>(response.data(),2+size);
        if(generation_?!llct1::decode_generation_snapshot(bytes,self_,decoded):!llct1::decode_snapshot(bytes,decoded))return {};
        Snapshot out{};out.count=decoded.count;out.self=translate(decoded.self);
        for(size_t i=0;i<out.count;++i){
            const auto& s=decoded.samples[i];
            out.rows[i]={s.slot,s.sequence,{s.pose.x,s.pose.y,s.pose.z},translate(s.key)};
        }
        return out;
    }
    void close()noexcept {
        admitted_=false;
        if(fd_>=0){(void)shutdown(fd_,SHUT_RDWR);(void)::close(fd_);fd_=-1;}
    }
};
static std::optional<long> number(const char* text) {
    if(!text||!*text)return {};
    char* end=nullptr;errno=0;const auto n=std::strtol(text,&end,10);
    if(errno||*end||n<=0||n>0x7fffffff)return {};
    return n;
}
int main(int argc,char** argv){
    if(argc!=4)return 10;
    auto fd=number(argv[1]),parent=number(argv[2]);
    std::string_view mode=argv[3];
    const bool generation=mode.starts_with("gen-");
    if(generation)mode.remove_prefix(4);
    if(!fd||!parent)return 11;
    if(!valid_probe_environment())return mode=="bad-profile"?0:12;
    TestChannel channel;
    if(!channel.adopt(int(*fd),pid_t(*parent),generation))return (mode=="wrong-parent"||mode=="bad-greeting")?0:13;
    if(mode=="bad-profile"||mode=="wrong-parent"||mode=="bad-greeting")return 14;
    if(mode!="normal"&&mode!="cancel"&&mode!="suspend"&&mode!="revoked"&&mode!="malformed"&&mode!="stalled")return 15;
    FrameMailbox mailbox;
    MailboxPump pump(mailbox);
    std::thread worker([&]{(void)pump.run_fixture(channel,1,channel.self());});
    // This no-game fixture must not simulate the 120-frame stability check
    // using wall-clock sleeps. macOS timer coalescing on a background runner
    // can stretch each sleep until the entire admission budget is spent.
    // The real mailbox still requires its 120 stable frames and the worker
    // capture/exchange/cancellation bounds remain unchanged.
    const auto admission_until=Clock::now()+8s;
    while(pump.state()!=MailboxPump::State::Live&&pump.state()!=MailboxPump::State::Closed&&Clock::now()<admission_until)
        std::this_thread::sleep_for(2ms);
    const auto live=pump.state()==MailboxPump::State::Live;
    constexpr SceneWitness fixtureScene{123,0,0,SceneRole::OutsideCar};
    const auto warmStart=Clock::now()-121us;
    if(live)for(unsigned frame=0;frame<121;++frame)mailbox.frame({1,2,3},warmStart+frame*1us,fixtureScene);
    while(live&&pump.state()==MailboxPump::State::Live&&!channel.sent.load()&&Clock::now()<admission_until){
        mailbox.frame({1,2,3},Clock::now(),fixtureScene);
        std::this_thread::sleep_for(2ms);
    }
    const auto until=Clock::now()+4s;
    const auto sent=channel.sent.load()!=0;
    bool observed=false;
    const auto started=Clock::now();
    if(mode=="cancel")pump.request_stop();
    if(mode=="suspend")mailbox.suspend(); // game-frame safety, not a worker callback
    while(pump.state()!=MailboxPump::State::Closed&&Clock::now()<until){
        if(mode=="normal"||mode=="revoked"||mode=="malformed")
            mailbox.frame({1,2,3},Clock::now(),fixtureScene);
        if(mode=="normal"){
            auto s=mailbox.peers(Clock::now());
            if(s&&s->count==1&&s->rows[0].position.x==7.f&&s->rows[0].position.y==2.f&&s->rows[0].position.z==3.f&&
               (generation?(s->self==channel.self()&&s->rows[0].key.valid()&&s->rows[0].key.epoch==s->self.epoch&&s->rows[0].key!=s->self):s->self.empty())){
                observed=true;pump.request_stop();
            }
        }
        std::this_thread::sleep_for(2ms);
    }
    const auto completed=pump.state()==MailboxPump::State::Closed;
    const auto elapsed=Clock::now()-started;
    pump.request_stop();
    worker.join();
    if(!live||!sent||!completed||mailbox.admitted()||mailbox.peers(Clock::now())){
        std::cerr<<"MAC MAILBOX fixture incomplete: live="<<live<<" sent="<<sent<<" closed="<<completed<<std::endl;
        return 16;
    }
    if(mode=="normal"&&!observed)return 17;
    if(mode!="normal"&&(elapsed>750ms||channel.sent.load()!=1))return 18;
    std::cout<<"MAC MAILBOX IPC FIXTURE "<<mode<<" PASSED\n";
}
