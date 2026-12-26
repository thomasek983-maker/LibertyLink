// SPDX-License-Identifier: GPL-3.0-only
#include "../game-client/community_pipe_client.h"
#include <cwchar>
#ifdef _WIN32
int wmain(int argc,wchar_t**argv) {
    if(argc!=3)return 1;
    wchar_t*end=nullptr;
    unsigned long pid=wcstoul(argv[2],&end,10);
    if(!pid||!end||*end)return 2;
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
