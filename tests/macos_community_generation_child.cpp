// Standalone CIP2 synthetic generation-key consumer. No native game hook.
#define main cip1_test_original_main
#include "macos_community_pipe_child.cpp"
#undef main
#include <algorithm>
#include <map>
using Key=std::array<bytes,24>;
struct Row{std::uint32_t sequence;float x,y,z;};
static bool key_valid(const Key& k){return std::any_of(k.begin(),k.begin()+16,[](bytes b){return b!=0;})&&std::any_of(k.begin()+16,k.end(),[](bytes b){return b!=0;});}
int main(int argc,char** argv){
    if(argc!=4||std::string_view(argv[3])!="generation")return 2;
    pid_t parent=pid_t(std::strtol(argv[2],nullptr,10));if(parent!=getppid())return 3;
    int fd=connect_peer(argv[1],parent);if(fd<0)return 4;
    auto until=clock_type::now()+std::chrono::seconds(3);std::array<bytes,28> hello{};
    if(!exact(fd,hello.data(),hello.size(),false,until)||std::string_view(reinterpret_cast<char*>(hello.data()),4)!="CIP2"){close(fd);return 5;}
    Key own{};std::copy_n(hello.data()+4,24,own.begin());if(!key_valid(own)){close(fd);return 6;}
    std::array<bytes,13> p{};p[0]='P';put(p.data()+1,std::bit_cast<std::uint32_t>(4.0f));put(p.data()+5,std::bit_cast<std::uint32_t>(5.0f));put(p.data()+9,std::bit_cast<std::uint32_t>(6.0f));
    std::array<bytes,122> t{};until=clock_type::now()+std::chrono::seconds(12);
    if(!exact(fd,p.data(),p.size(),true,until)||!exact(fd,t.data(),2,false,until)||t[0]!='T'||t[1]>3||(t[1]&&!exact(fd,t.data()+2,40*t[1],false,until))){close(fd);return 7;}
    std::map<Key,Row> snapshot;
    for(size_t i=0;i<t[1];++i){const auto* row=t.data()+2+40*i;Key k{};std::copy_n(row,24,k.begin());Row r{word(row+24),std::bit_cast<float>(word(row+28)),std::bit_cast<float>(word(row+32)),std::bit_cast<float>(word(row+36))};
      if(!key_valid(k)||!std::equal(k.begin(),k.begin()+16,own.begin())||k==own||!r.sequence||!valid(r.x)||!valid(r.y)||!valid(r.z)||!snapshot.emplace(k,r).second){close(fd);return 8;}}
    if(snapshot.size()!=1||snapshot.begin()->second.sequence!=1||snapshot.begin()->second.x!=1.f||snapshot.begin()->second.y!=2.f||snapshot.begin()->second.z!=3.f){close(fd);return 9;}
    bytes q='Q';bool ok=exact(fd,&q,1,true,until);close(fd);return ok?0:10;
}
