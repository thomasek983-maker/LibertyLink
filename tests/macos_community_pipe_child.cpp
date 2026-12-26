// Standalone disposable CIP1 peer; not a game client.
#include <array>
#include <bit>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <poll.h>
#include <string_view>
#include <sys/socket.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <unistd.h>
using clock_type=std::chrono::steady_clock;
using bytes=std::uint8_t;
static bool waitfd(int fd,short events,clock_type::time_point deadline){
    while(clock_type::now()<deadline){auto ms=std::chrono::duration_cast<std::chrono::milliseconds>(deadline-clock_type::now()).count(); pollfd p{fd,events,0};int n=poll(&p,1,int(ms>0?ms:1));if(n<0&&errno==EINTR)continue;if(n<=0) return false;return (p.revents&events)!=0;}return false;
}
static bool exact(int fd,bytes* p,size_t n,bool write,clock_type::time_point deadline){
    while(n){if(!waitfd(fd,write?POLLOUT:POLLIN,deadline))return false;ssize_t k=write?send(fd,p,n,0):recv(fd,p,n,0);if(k<0&&(errno==EINTR||errno==EAGAIN||errno==EWOULDBLOCK))continue;if(k<=0||size_t(k)>n)return false;p+=k;n-=k;}return true;
}
static int connect_peer(const char* path,pid_t expected){
    if(std::strlen(path)>=sizeof(sockaddr_un::sun_path)||expected<=0)return -1;
    int fd=socket(AF_UNIX,SOCK_STREAM,0),one=1;
    if(fd<0)return -1;
    auto fail=[&](){close(fd);return -1;};
    if(fcntl(fd,F_SETFL,fcntl(fd,F_GETFL)|O_NONBLOCK)<0||fcntl(fd,F_SETFD,FD_CLOEXEC)<0||setsockopt(fd,SOL_SOCKET,SO_NOSIGPIPE,&one,sizeof(one)))return fail();
    sockaddr_un a{};a.sun_family=AF_UNIX;a.sun_len=sizeof(a);std::strcpy(a.sun_path,path);
    auto until=clock_type::now()+std::chrono::seconds(3);
    if(connect(fd,reinterpret_cast<sockaddr*>(&a),sizeof(a))<0){if(errno!=EINPROGRESS||!waitfd(fd,POLLOUT,until))return fail();int err=0;socklen_t n=sizeof(err);if(getsockopt(fd,SOL_SOCKET,SO_ERROR,&err,&n)||err)return fail();}
    uid_t uid=0;gid_t gid=0;pid_t pid=0;socklen_t n=sizeof(pid);
    if(getpeereid(fd,&uid,&gid)||uid!=geteuid()||getsockopt(fd,SOL_LOCAL,LOCAL_PEERPID,&pid,&n)||n!=sizeof(pid)||pid!=expected)return fail();
    return fd;
}
static std::uint32_t word(const bytes* p){return (std::uint32_t(p[0])<<24)|(std::uint32_t(p[1])<<16)|(std::uint32_t(p[2])<<8)|p[3];}
static void put(bytes* p,std::uint32_t v){for(int i=0;i<4;i++)p[i]=bytes(v>>(24-i*8));}
static bool valid(float v){return std::isfinite(v)&&std::abs(v)<=100000.f;}
int main(int argc,char** argv){
    if(argc!=4)return 2;
    pid_t parent=pid_t(std::strtol(argv[2],nullptr,10)); if(parent!=getppid())return 2;
    std::string_view mode=argv[3];
    if(mode=="timeout"){sleep(6);return 3;}
    if(mode=="wrong-peer"){
        pid_t child=fork();if(child<0)return 4;
        if(child>0){int status=0;waitpid(child,&status,0);return 0;}
        int fd=connect_peer(argv[1],parent);if(fd>=0){bytes b=0;exact(fd,&b,1,false,clock_type::now()+std::chrono::seconds(2));close(fd);}return 0;
    }
    int fd=connect_peer(argv[1],mode=="wrong-launcher"?parent+1:parent);
    if(mode=="wrong-launcher") {if(fd>=0){close(fd);return 11;}return 0;}
    if(fd<0)return 5;
    auto until=clock_type::now()+std::chrono::seconds(3);
    std::array<bytes,4> tag{};if(!exact(fd,tag.data(),tag.size(),false,until)||tag!=std::array<bytes,4>{'C','I','P','1'}){close(fd);return 6;}
    if(mode=="malformed"){bytes op='X';exact(fd,&op,1,true,until);close(fd);return 0;}
    std::array<bytes,13> p{};p[0]='P';put(p.data()+1,std::bit_cast<std::uint32_t>(4.0f));put(p.data()+5,std::bit_cast<std::uint32_t>(5.0f));put(p.data()+9,std::bit_cast<std::uint32_t>(6.0f));
    std::array<bytes,53> s{};until=clock_type::now()+std::chrono::seconds(12);
    if(!exact(fd,p.data(),p.size(),true,until)||!exact(fd,s.data(),2,false,until)||s[0]!='S'||s[1]>3|| (s[1]&&!exact(fd,s.data()+2,s[1]*17,false,until))){close(fd);return 8;}
    // Fixture requires an actual peer sample supplied by the synthetic TLS server.
    if(s[1]!=1||s[2]>3||word(s.data()+3)!=1||!valid(std::bit_cast<float>(word(s.data()+7)))||std::bit_cast<float>(word(s.data()+7))!=1.f||std::bit_cast<float>(word(s.data()+11))!=2.f||std::bit_cast<float>(word(s.data()+15))!=3.f){close(fd);return 9;}
    bytes q='Q';bool ok=exact(fd,&q,1,true,until);close(fd);return ok?0:10;
}
