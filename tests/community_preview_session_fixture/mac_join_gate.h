// SPDX-License-Identifier: GPL-3.0-only
// Offline fixture only. Do not include in production main or game frame.
// The only way from a proven one-use profile to a Community session on Mac.
// llmp_community_profile.h is unchanged and still decides about the profile:
// everything here comes after it, and any failure means "do not start", never
// a story or LAN start. The launcher side is CommunityPreviewJoin.swift.
#pragma once
#include "llmp_community_preview.h"
#include "llmp_community_profile.h"

namespace llmp_community {
inline constexpr std::string_view join_argument="--llmp-community-join";

// Set once in main(), before any other thread, only by a passed join_startup.
// Never destroyed: no game frame or exit handler may wait for the worker. At
// process exit the launcher sees the closed socket and tells the server.
inline PreviewClient*& joined_slot() noexcept {static PreviewClient* one=nullptr;return one;}
inline PreviewClient* joined() noexcept {return joined_slot();}
// Script thread: there is no usable player position in this frame.
inline void frame_unsafe() noexcept {
    if(auto* join=joined())(void)join->frame(std::nullopt,Clock::now());
    else mailbox().suspend();
}

inline bool overlapping(const fs::path& a,const fs::path& b) {
    const auto inside=[](const fs::path& x,const fs::path& y){
        const auto r=x.lexically_relative(y);return !r.empty()&&*r.begin()!="..";};
    return inside(a,b)||inside(b,a);
}
// Exactly: <engine> --llmp-community-join <handoff> --game-dir <game>.
// Static text only; never a path, account or environment value.
inline const char* join_failure(int argc,char** argv,pid_t launcher) noexcept {
    try {
        if(argc!=5||argv[1]!=join_argument||std::string_view(argv[3])!="--game-dir")return "invocation";
        if(const char* why=probe_failure())return why;
        const fs::path root(value("LLMP_COMMUNITY_ISOLATED_ROOT")),handoff(argv[2]),game(argv[4]);
        if(!private_canonical_dir(handoff)||overlapping(handoff,root.parent_path()))return "handoff-directory";
        std::error_code ec;
        if(!game.is_absolute()||fs::canonical(game,ec)!=game||ec||!fs::is_directory(game,ec)||
           overlapping(game,root.parent_path())||overlapping(game,handoff))return "game-directory";
        if(launcher<=1)return "launcher";
        const auto offer=PreviewChannel::discover(handoff.string(),launcher);
        if(!offer)return "descriptor";
        struct stat s{};
        if(::lstat((handoff/offer->pipe).c_str(),&s)||!S_ISSOCK(s.st_mode)||s.st_uid!=::geteuid()||(s.st_mode&077))return "socket";
        size_t count=0;
        for(fs::directory_iterator it(handoff,ec),end;!ec&&it!=end;it.increment(ec))++count;
        if(ec||count!=2)return "handoff-layout";
        return nullptr;
    } catch(...) {return "join-exception";}
}
enum class JoinStart { NotAsked, Ready, Refused };
// First call of main(). On Ready the arguments become an ordinary engine start
// without its own launcher window, which would read the player's preferences.
inline JoinStart join_startup(int& argc,char** argv) noexcept {
    bool asked=false;
    for(int i=1;i<argc;++i)asked|=argv[i]==join_argument;
    if(!asked)return JoinStart::NotAsked;
    const pid_t launcher=::getppid();
    if(joined()||join_failure(argc,argv,launcher))return JoinStart::Refused;
    try {joined_slot()=new PreviewClient(mailbox(),argv[2],launcher);} catch(...) {return JoinStart::Refused;}
    static char quiet[]="--no-launcher",directory[]="--game-dir";
    // The engine's own launcher would set this; without it the renderer falls
    // back to a slow path. The exact environment was already checked above.
    ::setenv("GTAIV_GFX","metal",0);
    argv[1]=quiet;argv[2]=directory;argv[3]=argv[4];argv[4]=nullptr;argc=4;
    return JoinStart::Ready;
}
}
