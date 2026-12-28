// SPDX-License-Identifier: GPL-3.0-only
#include "../game-client/community_frame_driver.h"
#include <cwchar>
#include <thread>
#include <chrono>
#ifdef _WIN32
int wmain(int argc,wchar_t**argv) {
    if(argc!=3&&argc!=4)return 1;
    wchar_t*end=nullptr;
    unsigned long pid=wcstoul(argv[2],&end,10);
    if(!pid||!end||*end)return 2;
    if(argc==4&&(std::wstring_view(argv[3])==L"frame"||std::wstring_view(argv[3])==L"frame-generation")){
        const bool generation=std::wstring_view(argv[3])==L"frame-generation";
        llct1::FrameBridge bridge;
        if(bridge.start(argv[1],pid,false,generation))return 10;
        if(generation){
            // Existing actual CurrentUserOnly pipe fixture now exercises the
            // observer API with EXPLICITLY SYNTHETIC local samples. No GTA,
            // real profile witness or actual native admission is claimed.
            llct1::PrivatePoseObserver observer;
            using O=llct1::PrivatePoseObserver::Status;
            using Clock=llct1::FrameMailbox::Clock;
            using namespace std::chrono_literals;
            bool safe=true;
            auto sample=[&]()->std::optional<llct1::LocalFrame>{if(!safe)return {};return llct1::LocalFrame{{0,9,0x6F0783F5u},{9,10,11}};};
            auto warm=Clock::now()-8ms*llct1::NativeFrameDriver::stableFrames;
            for(unsigned i=0;i<llct1::NativeFrameDriver::stableFrames;++i){
                warm+=8ms;
                const auto expected=i+1==llct1::NativeFrameDriver::stableFrames?O::Ready:O::Warming;
                if(observer.frame<llct1::FrameBridge>(nullptr,true,true,true,warm,sample)!=expected)return 15;
            }
            if(!bridge.start(argv[1],pid,true,true))return 11;
            const auto limit=GetTickCount64()+6000;
            bool got=false;
            while(GetTickCount64()<limit){
                const auto result=observer.frame(&bridge,true,true,true,Clock::now(),sample);
                if(result==O::Stopped||result==O::Blocked||result==O::Unsafe)return 12;
                if(result==O::SnapshotObserved){got=true;break;}
                std::this_thread::sleep_for(8ms);
            }
            if(!got||!observer.peer_count())return 13;
            safe=false;
            if(observer.frame(&bridge,true,true,true,Clock::now(),sample)!=O::Unsafe||observer.peer_count())return 14;
            llct1::Snapshot data{};if(bridge.try_snapshot(data))return 14;
            return 0;
        }
        if(!bridge.start(argv[1],pid,true,false))return 11;
        auto limit=GetTickCount64()+6000;
        llct1::FrameInput frame{true,true,true,true,{9,10,11}};
        llct1::Snapshot data{};
        bool got=false;
        while(GetTickCount64()<limit){
            if(bridge.state()==llct1::FrameBridge::State::Closed)return 12;
            bridge.offer(frame);
            if(bridge.try_snapshot(data)){got=true;break;}
            std::this_thread::sleep_for(std::chrono::milliseconds(8));
        }
        if(!got||data.self.valid()!=generation)return 13;
        // Entering an unsafe world must invalidate all snapshots immediately,
        // without blocking the simulated main frame callback.
        frame.free_roam=false;
        bridge.offer(frame);
        if(bridge.try_snapshot(data))return 14;
        return 0;
    }
        if(argc==4&&std::wstring_view(argv[3])==L"scene"){
        using namespace std::chrono_literals;
        using Clock=llct1::FrameMailbox::Clock;
        using O=llct1::PrivatePoseObserver::Status;
        llct1::FrameBridge bridge;
        llct1::PrivatePoseObserver observer;
        auto sample=[]()->std::optional<llct1::LocalFrame>{return llct1::LocalFrame{{0,9,0x6F0783F5u},{9,10,11}};};
        auto warm=Clock::now()-8ms*llct1::NativeFrameDriver::stableFrames;
        for(unsigned i=0;i<llct1::NativeFrameDriver::stableFrames;++i){
            warm+=8ms;
            if(observer.frame<llct1::FrameBridge>(nullptr,true,true,true,warm,sample)!=(i+1==llct1::NativeFrameDriver::stableFrames?O::Ready:O::Warming))return 31;
        }
        if(!bridge.start(argv[1],pid,true,true,true))return 32;
        std::optional<llct1::SceneView> first;bool later=false,peer=false;
        const auto limit=Clock::now()+5s;
        while(Clock::now()<limit){
            const auto now=Clock::now();
            auto state=observer.frame(&bridge,true,true,true,now,sample);
            if(state==O::Stopped||state==O::Blocked||state==O::Unsafe)return 33;
            if(observer.peer_count()&&*observer.peer_count()>0)peer=true;
            llct1::SceneView scene{};
            if(bridge.try_scene(scene,now)){
                if(!first)first=scene;
                else if(scene.tick<first->tick)return 34;
                else if(scene.tick>first->tick)later=true;
            }
            std::this_thread::sleep_for(8ms);
        }
        if(!first||!peer||!later)return 35;
        bridge.request_stop();
        llct1::SceneView stale{};if(bridge.try_scene(stale))return 36;
        return 0;
    }
    if(argc==4) {
        if(std::wstring_view(argv[3])!=L"cancel")return 6;
        HANDLE stop=CreateEventW(nullptr,TRUE,FALSE,nullptr);
        if(!stop)return 7;
        int result=0;
        {
            llct1::PipeClient pipe(stop);
            if(!pipe.connect(argv[1],pid)) result=8;
            else {
                llct1::Snapshot data{};
                auto start=GetTickCount64();
                std::thread cancel([&]{std::this_thread::sleep_for(std::chrono::milliseconds(250));SetEvent(stop);});
                bool accepted=pipe.exchange({9,10,11},data);
                cancel.join();
                if(accepted||GetTickCount64()-start>3500)result=9;
            }
        }
        CloseHandle(stop);
        return result;
    }
    llct1::PipeClient pipe;
    if(!pipe.connect(argv[1],pid))return 3;
    llct1::Snapshot data{};
    if(!pipe.exchange({9,10,11},data))return 4;
    if(!pipe.exchange({10,11,12},data))return 5;
    pipe.leave();
    return 0;
}
#else
int main(){return 1;}
#endif
