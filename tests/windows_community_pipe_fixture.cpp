// SPDX-License-Identifier: GPL-3.0-only
#include "../game-client/community_frame_bridge.h"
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
        if(!bridge.start(argv[1],pid,true,generation))return 11;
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
