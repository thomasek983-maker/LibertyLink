// SPDX-License-Identifier: GPL-3.0-only
// Narrow Mac Community join: position only, same CWS2 local wire, budget and
// server rules as the Windows preview. NOT connected to the game. Nothing in
// the pinned trainer includes this file, startup() still refuses every live
// Community launch, and no allocation, vehicle or world call exists here.
//
// Platform boundary (see docs/COMMUNITY-MAC-JOIN.md):
//  - the game adapter calls PreviewClient::frame() from the script thread;
//  - the launcher owns TLS, account and tickets, and offers one private
//    directory with a 64-byte LCP1 descriptor and a one-use socket.
#pragma once
#include "llmp_community_frame.h"
#include "../../game-client/community_pipe_client.h"
#include "../../game-client/community_preview_rendezvous.h"
#include "../../game-client/community_session_budget.h"
#include <atomic>
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <poll.h>
#include <string>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <thread>
#include <time.h>
#include <unistd.h>

namespace llmp_community {
// Pure connection state-machine seam: 0=started/connected, 1=pending,
// negative=failed; wait returns 0=keep waiting, positive=ready, negative=failed.
// The production stop predicate contains BOTH a monotonic deadline and cancellation.
template<class Begin, class Wait, class Verify, class Stop>
bool preview_connect_bounded(Begin begin,Wait wait,Verify verify,Stop stopping)noexcept{
    if(stopping())return false;
    const int started=begin();
    if(started<0)return false;
    if(started>0){
        for(;;){
            if(stopping())return false;
            const int ready=wait();
            if(ready<0)return false;
            if(ready>0)break;
        }
    }
    return !stopping()&&verify()&&!stopping();
}
// Blocking calls belong to the dedicated worker only. Every wait is bounded.
class PreviewChannel {
    int fd_=-1;
    static int left(Clock::time_point until)noexcept{
        const auto ms=std::chrono::duration_cast<std::chrono::milliseconds>(until-Clock::now()).count();
        return ms<=0?0:ms>20?20:int(ms);
    }
    // cancel==nullptr is reserved for the farewell: stop is why we leave.
    bool exact(void* data,size_t size,bool write,Clock::time_point until,const std::atomic<bool>* cancel)noexcept{
        auto* p=static_cast<uint8_t*>(data);
        while(size){
            if(fd_<0||(cancel&&cancel->load())||Clock::now()>=until)return false;
            pollfd ready{fd_,short(write?POLLOUT:POLLIN),0};
            const int got=::poll(&ready,1,left(until));
            if(got<0&&errno!=EINTR)return false;
            if(got<=0)continue;
#ifdef MSG_NOSIGNAL
            const auto n=write?::send(fd_,p,size,MSG_NOSIGNAL) : ::recv(fd_,p,size,0);
#else
            const auto n=write?::send(fd_,p,size,0) : ::recv(fd_,p,size,0); // SO_NOSIGPIPE set
#endif
            if(n<0&&(errno==EINTR||errno==EAGAIN))continue;
            if(n<=0)return false;
            p+=n;size-=size_t(n);
        }
        return true;
    }
    static bool peer_is(int fd,pid_t launcher)noexcept{
        pid_t pid=0;uid_t uid=uid_t(-1);
#ifdef __APPLE__
        gid_t gid=0;socklen_t size=sizeof pid;
        if(::getpeereid(fd,&uid,&gid)||::getsockopt(fd,SOL_LOCAL,LOCAL_PEERPID,&pid,&size))return false;
#else
        struct {pid_t pid;uid_t uid;gid_t gid;} peer{};socklen_t size=sizeof peer;
        if(::getsockopt(fd,SOL_SOCKET,SO_PEERCRED,&peer,&size))return false;
        pid=peer.pid;uid=peer.uid;
#endif
        return pid==launcher&&uid==::geteuid();
    }
public:
    PreviewChannel()=default;
    PreviewChannel(const PreviewChannel&)=delete;
    PreviewChannel& operator=(const PreviewChannel&)=delete;
    ~PreviewChannel(){close();}
    void close()noexcept{if(fd_>=0)::close(fd_);fd_=-1;}
    // The directory must be a real, owner-only one; the descriptor a small
    // regular owner-only file. The kernel, not the file, proves the launcher.
    static std::optional<llct1::PreviewDescriptor> discover(const std::string& directory,pid_t launcher)noexcept{
        const int dir=::open(directory.c_str(),O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);
        if(dir<0)return {};
        struct stat info{};std::array<uint8_t,llct1::preview_descriptor_size+1> raw{};ssize_t got=-1;
        if(!::fstat(dir,&info)&&info.st_uid==::geteuid()&&!(info.st_mode&077)){
            const int file=::openat(dir,"descriptor",O_RDONLY|O_NOFOLLOW|O_NONBLOCK|O_CLOEXEC);
            if(file>=0){
                if(!::fstat(file,&info)&&S_ISREG(info.st_mode)&&info.st_uid==::geteuid()&&!(info.st_mode&077))
                    got=::read(file,raw.data(),raw.size());
                ::close(file);
            }
        }
        ::close(dir);
        if(got!=ssize_t(llct1::preview_descriptor_size))return {};
#ifdef __APPLE__
        // Match the launcher DispatchTime uptime clock, including across sleep.
        const auto now=::clock_gettime_nsec_np(CLOCK_UPTIME_RAW)/1000000u;
#else
        const auto now=std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now().time_since_epoch()).count();
#endif
        try {
            auto value=llct1::decode_preview_descriptor(std::span<const uint8_t>(raw.data(),llct1::preview_descriptor_size),uint64_t(now));
            if(value&&pid_t(value->launcher_pid)==launcher)return value;
        } catch(...) {}
        return {};
    }
    bool connect(const std::string& directory,const std::string& name,pid_t launcher,const std::atomic<bool>& stop)noexcept{
        close();
        sockaddr_un at{};at.sun_family=AF_UNIX;
        if(directory.size()+1+name.size()>=sizeof at.sun_path)return false;
        std::memcpy(at.sun_path,directory.data(),directory.size());at.sun_path[directory.size()]='/';
        std::memcpy(at.sun_path+directory.size()+1,name.data(),name.size());
        fd_=::socket(AF_UNIX,SOCK_STREAM,0);
        if(fd_<0)return false;
        const int flags=::fcntl(fd_,F_GETFL),fdflags=::fcntl(fd_,F_GETFD);
        if(flags<0||fdflags<0||::fcntl(fd_,F_SETFL,flags|O_NONBLOCK)<0||
           ::fcntl(fd_,F_SETFD,fdflags|FD_CLOEXEC)<0){close();return false;}
#ifdef __APPLE__
        const int on=1;
        if(::setsockopt(fd_,SOL_SOCKET,SO_NOSIGPIPE,&on,sizeof on)){close();return false;}
#endif
        const auto until=Clock::now()+std::chrono::seconds(1);
        const auto cancelled=[&]{return stop.load()||Clock::now()>=until;};
        const auto begin=[&]{
            if(!::connect(fd_,reinterpret_cast<const sockaddr*>(&at),sizeof at))return 0;
            // A full AF_UNIX backlog can return EAGAIN; fail safely and use
            // the existing back-off rather than a potentially blocking retry.
            return errno==EINPROGRESS||errno==EALREADY||errno==EINTR?1:-1;
        };
        const auto wait=[&]{
            pollfd ready{fd_,POLLOUT,0};const int got=::poll(&ready,1,left(until));
            if(got<0)return errno==EINTR?0:-1;
            if(got==0)return 0;
            return (ready.revents&POLLOUT)&&!(ready.revents&(POLLERR|POLLHUP|POLLNVAL))?1:-1;
        };
        const auto verify=[&]{
            int error=0;socklen_t size=sizeof error;
            return !::getsockopt(fd_,SOL_SOCKET,SO_ERROR,&error,&size)&&!error&&peer_is(fd_,launcher);
        };
        if(!preview_connect_bounded(begin,wait,verify,cancelled)){close();return false;}
        return true;
    }
    std::optional<llct1::PeerKey> greeting(const std::atomic<bool>& stop)noexcept{
        std::array<uint8_t,28> raw{};
        if(!exact(raw.data(),raw.size(),false,Clock::now()+std::chrono::seconds(35),&stop)||std::memcmp(raw.data(),"CWS2",4))return {};
        const auto key=llct1::decode_key(raw.data()+4);
        if(!key.valid())return {};
        return key;
    }
    bool exchange(llct1::Pose at,const llct1::PeerKey& self,llct1::Snapshot& out,Clock::time_point until,const std::atomic<bool>& stop)noexcept{
        std::array<uint8_t,13> message{};std::array<uint8_t,122> reply{};
        if(!llct1::encode_pose(at,message)||!exact(message.data(),message.size(),true,until,&stop)||
           !exact(reply.data(),2,false,until,&stop)||reply[0]!='T'||reply[1]>3||
           !exact(reply.data()+2,40u*reply[1],false,until,&stop))return false;
        return llct1::decode_generation_snapshot(std::span<const uint8_t>(reply.data(),2+40u*reply[1]),self,out);
    }
    bool scene(const llct1::PeerKey& self,std::optional<llct1::SceneView>& last,Clock::time_point until,const std::atomic<bool>& stop)noexcept{
        uint8_t ask='W';std::array<uint8_t,36> reply{};llct1::SceneView view{};
        if(!exact(&ask,1,true,until,&stop)||!exact(reply.data(),reply.size(),false,until,&stop)||
           !llct1::decode_scene(reply,self,last,view))return false;
        last=view;return true;
    }
    // Written to the launcher only; never proof that the server closed.
    bool leave()noexcept{
        uint8_t quit='Q';
        const bool written=exact(&quit,1,true,Clock::now()+std::chrono::seconds(1),nullptr);
        close();return written;
    }
};

class PreviewClient {
public:
    struct Ended {const char* why;bool leave_sent;}; // static text, no player data
    struct Qualification {uint64_t scene,ped;}; // purely local admission continuity, never serialized
private:
    FrameMailbox& box_;
    const std::string directory_;
    const pid_t launcher_;
    std::atomic<bool> stop_{false};
    std::atomic<uint64_t> scene_epoch_{1},ped_epoch_{1}; // admission witness; never sent
    std::atomic<unsigned> steady_{0};
    std::atomic<const char*> ended_{nullptr};std::atomic<bool> leave_sent_{false};std::atomic<unsigned> endings_{0};
    // Script thread only.
    uint32_t ped_=0;std::optional<SceneWitness> scene_;Clock::time_point last_{};
    std::thread worker_;

    bool sleep(std::chrono::milliseconds time)const noexcept{
        const auto until=Clock::now()+time;
        while(!stop_.load()&&Clock::now()<until)std::this_thread::sleep_for(std::chrono::milliseconds(20));
        return !stop_.load();
    }
    const char* pump(PreviewChannel& channel,const llct1::PeerKey& self,uint64_t admitted_ped_epoch){
        using namespace std::chrono_literals;using Budget=llct1::SessionBudget;
        const auto began=Clock::now();auto published=began;Clock::time_point scene_at{};
        std::optional<llct1::SceneView> view;Budget budget;
        const auto failed=[&]{return budget.expired(Clock::now())?"Server reply is late":"Launcher or server closed the session";};
        for(;;std::this_thread::sleep_for(20ms)){
            if(stop_.load())return "Session stopped by the game";
            if(ped_epoch_.load()!=admitted_ped_epoch)return "Player character changed";
            const auto item=box_.take(Clock::now());
            const auto now=Clock::now();
            if(budget.expired(now)||(!budget.active()&&now-began>10s))return "No safe player position";
            if(budget.active()&&now-published>5s)return "Server replies are too slow";
            if(!item||!box_.can_send_now(*item))continue;
            const auto& at=item->position;
            switch(budget.check(at.x,at.y,at.z,now)){
                case Budget::Verdict::Expired:return "No safe player position";
                case Budget::Verdict::Moved:return "Player was moved far away";
                case Budget::Verdict::Send:break;
            }
            llct1::Snapshot wire{};
            budget.sending(at.x,at.y,at.z,Clock::now());
            if(!channel.exchange({at.x,at.y,at.z},self,wire,budget.deadline(),stop_))return failed();
            Snapshot peers{};peers.count=uint8_t(wire.count);peers.self={self.epoch,self.generation};
            for(unsigned i=0;i<wire.count;++i){const auto& p=wire.samples[i];
                peers.rows[i]={0,p.sequence,{p.pose.x,p.pose.y,p.pose.z},{p.key.epoch,p.key.generation}};}
            if(box_.publish_now(*item,peers))published=Clock::now();
            if((scene_at==Clock::time_point{}||Clock::now()-scene_at>=1050ms)&&budget.deadline()-Clock::now()>800ms){
                if(!channel.scene(self,view,budget.deadline(),stop_))return failed();
                (void)box_.publish_scene(*item,{view->tick,view->minute,view->weather},Clock::now());
                scene_at=Clock::now();
            }
        }
    }
    void run()noexcept{
        uint64_t generation=0;unsigned failures=0;
        while(!stop_.load()){
            const auto witness=qualification();
            if(!witness){if(!sleep(std::chrono::milliseconds(25)))break;continue;}
            bool live=false,left=false;const char* why="Open the LibertyLink launcher and join again";
            try {
                PreviewChannel channel;
                if(const auto offer=PreviewChannel::discover(directory_,launcher_)){
                    why="Launcher or server did not accept the session";
                    if(channel.connect(directory_,offer->pipe,launcher_,stop_))if(const auto self=channel.greeting(stop_)){
                        // A delayed greeting is not a new qualified scene.
                        // A stale admission is immediately closed with Q.
                        if(still_qualified(*witness)&&box_.begin(++generation,{self->epoch,self->generation})){
                            if(still_qualified(*witness)){live=true;why=pump(channel,*self,witness->ped);}
                            else why="Player scene changed during admission";
                            (void)box_.end(generation);
                        }else why="Player scene changed during admission";
                        left=channel.leave();
                    }
                }
            } catch(...) {why="Session worker failed";(void)box_.end(generation);}
            leave_sent_.store(left);ended_.store(why);endings_.fetch_add(1);
            steady_.store(0);
            failures=live?0:std::min(failures+1,3u);
            if(!sleep(std::chrono::seconds(5u<<failures)))break;
        }
    }
public:
    PreviewClient(FrameMailbox& box,std::string directory,pid_t launcher):box_(box),directory_(std::move(directory)),launcher_(launcher){}
    PreviewClient(const PreviewClient&)=delete;
    PreviewClient& operator=(const PreviewClient&)=delete;
    // Never destroy from a game frame: joins the worker (bounded waits).
    ~PreviewClient(){request_stop();if(worker_.joinable())worker_.join();}
    void start(){if(!worker_.joinable())worker_=std::thread([this]{run();});}
    void request_stop()noexcept{stop_.store(true);}
    bool still_qualified(const Qualification& witness)const noexcept{
        return !stop_.load()&&steady_.load()>=120&&scene_epoch_.load()==witness.scene&&ped_epoch_.load()==witness.ped&&steady_.load()>=120;
    }
    std::optional<Qualification> qualification()const noexcept{
        Qualification witness{scene_epoch_.load(),ped_epoch_.load()};
        return still_qualified(witness)?std::optional<Qualification>{witness}:std::nullopt;
    }
    // Script thread, once per frame, never blocks. No value means "not safe":
    // mission, interior, cutscene, fade, dead, no control, unknown read. The
    // adapter reads both twice like LLMPCommunityFrame. A vehicle is allowed
    // because only position is claimed; it is not reported to anyone.
    struct Observation {Position position;SceneWitness scene;}; // full private native continuity witness
    bool frame(const std::optional<Observation>& seen,Clock::time_point now)noexcept{
        const bool in_time=last_==Clock::time_point{}||(now>last_&&now-last_<=std::chrono::milliseconds(250));
        if(now>last_)last_=now; // a rejected old timestamp never lowers the high-water
        if(!seen||!valid(seen->position)||!seen->scene.valid()||!in_time){
            steady_.store(0);scene_epoch_.fetch_add(1);scene_.reset();box_.suspend();return false;
        }
        // Keep the entire scene tuple, not just the ped or assumed outside-car.
        // Seat/driver/vehicle transitions invalidate the admission witness and
        // FrameMailbox requalifies its own capture epoch. Ped change remains terminal.
        if(!scene_||*scene_!=seen->scene){steady_.store(0);scene_epoch_.fetch_add(1);scene_=seen->scene;}
        if(ped_&&ped_!=seen->scene.ped){steady_.store(0);ped_epoch_.fetch_add(1);}
        ped_=seen->scene.ped;
        if(steady_.load()<120)steady_.fetch_add(1);
        return box_.frame(seen->position,now,seen->scene);
    }
    unsigned endings()const noexcept{return endings_.load();}
    Ended last()const noexcept{const char* why=ended_.load();return {why?why:"",leave_sent_.load()};}
};
}
