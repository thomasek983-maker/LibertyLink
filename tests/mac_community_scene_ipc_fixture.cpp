// SPDX-License-Identifier: GPL-3.0-only
// NO GAME. A child process uses an inherited one-use socketpair end owned by
// the disposable launcher harness. Reuse the repository's existing CWS2
// codec, explicit closed scene fixture; no production launch.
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
    bool admitted_=false,generation_=true;
    std::optional<llct1::SceneView> previous_;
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
    bool adopt(int inherited,pid_t expected_launcher){
        if(fd_!=-1||inherited<0||expected_launcher<=1||expected_launcher!=getppid())return false;
        fd_=inherited;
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
           tag!=std::array<uint8_t,4>{'C','W','S','2'})return false;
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
    template<class MaySend,class MayReceive>
    std::optional<DedicatedScene> scene(Clock::time_point deadline,const MaySend& maySend,const MayReceive& mayReceive){
        uint8_t op='W';std::array<uint8_t,36> reply{};llct1::SceneView result{};
        if(!exact(&op,1,true,deadline,maySend)||!exact(reply.data(),reply.size(),false,deadline,mayReceive)||
           !llct1::decode_scene(reply,self_,previous_,result))return {};
        previous_=result;return DedicatedScene{result.tick,result.minute,result.weather};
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
    if(argc!=2||!valid_probe_environment())return 10;
    auto parent=number(argv[1]);if(!parent)return 11;
    TestChannel channel;
    if(!channel.adopt(0,pid_t(*parent)))return 12;
    // stdin/stdout are duplicated endpoints of the same socketpair. The
    // worker exclusively owns stdin as bidirectional socket.
    FrameMailbox mailbox;MailboxPump pump(mailbox);
    std::thread worker([&]{(void)pump.run_fixture(channel,1,channel.self(),true);});
    auto limit=Clock::now()+4s;
    while(pump.state()!=MailboxPump::State::Live&&pump.state()!=MailboxPump::State::Closed&&Clock::now()<limit)
        std::this_thread::sleep_for(2ms);
    const bool live=pump.state()==MailboxPump::State::Live;
    constexpr SceneWitness safe{123,0,0,SceneRole::OutsideCar};
    const auto warm=Clock::now()-121us;
    if(live)for(unsigned i=0;i<121;++i)mailbox.frame({9,10,11},warm+i*1us,safe);
    std::optional<DedicatedScene> first;bool later=false,peer=false;
    limit=Clock::now()+5s;
    while(live&&pump.state()==MailboxPump::State::Live&&Clock::now()<limit){
        auto now=Clock::now();mailbox.frame({9,10,11},now,safe);
        if(auto peers=mailbox.peers(now);peers&&peers->count)peer=true;
        if(auto scene=mailbox.dedicated_scene(now)){if(!first)first=scene;else if(scene->tick>first->tick)later=true;}
        std::this_thread::sleep_for(8ms);
    }
    const bool remainedLive=pump.state()==MailboxPump::State::Live;
    pump.request_stop();worker.join();
    if(!live||!remainedLive||!peer||!first||!later||mailbox.dedicated_scene(Clock::now())||mailbox.admitted())return 13;
    return 0;
}
