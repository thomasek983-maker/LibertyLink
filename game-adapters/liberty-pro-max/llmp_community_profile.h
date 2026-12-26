// SPDX-License-Identifier: GPL-3.0-only
// Profile-probe boundary. Does not authorize a game launch nor enforce an OS sandbox.
#pragma once
#include <array>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string>
#include <string_view>
#include <sys/stat.h>
#include <unistd.h>
#if defined(__APPLE__)
#include <crt_externs.h>
#else
extern char** environ;
#endif

namespace llmp_community {
namespace fs = std::filesystem;
inline const char* value(const char* key) { const auto* v=std::getenv(key);return v?v:""; }
inline bool requested() { return std::getenv("LLMP_COMMUNITY_ISOLATED_ROOT") != nullptr ||
                                 std::getenv("LLMP_COMMUNITY_PROFILE_PROBE") != nullptr; }
inline bool private_canonical_dir(const fs::path& path) {
    std::error_code ec;
    if(path.empty()||!path.is_absolute()||path.lexically_normal()!=path||fs::canonical(path,ec)!=path||ec)return false;
    struct stat s{};
    return lstat(path.c_str(),&s)==0 && S_ISDIR(s.st_mode) && (s.st_mode&07777)==0700 && s.st_uid==getuid();
}
inline bool uuid_name(std::string_view s) {
    if(s.size()!=36)return false;
    for(size_t i=0;i<s.size();++i) {
        const auto c=s[i];
        if(i==8||i==13||i==18||i==23){if(c!='-')return false;}
        else if(!((c>='0'&&c<='9')||(c>='a'&&c<='f')))return false;
    }
    return true;
}
inline bool empty_dir(const fs::path& path) {
    std::error_code ec;
    fs::directory_iterator first(path,ec);
    return !ec&&first==fs::directory_iterator{};
}
// Match the exact Swift launcher envp. An unexpected or duplicate variable
// may carry credentials, loader configuration, or story/LAN/trainer flags.
inline bool exact_probe_env() {
    constexpr std::array required{"PATH","XDG_DATA_HOME","HOME","TMPDIR","XDG_CONFIG_HOME","XDG_CACHE_HOME",
        "LLMP_COMMUNITY_ISOLATED_ROOT","LLMP_COMMUNITY_PROFILE_PROBE","GTAIV_SAVE_SYNC","GTAIV_ACHIEVEMENTS",
        "GTAIV_STEAM_ACHIEVEMENTS","GTAIV_TRAINER","GTAIV_CONTINUE","GTAIV_SKIP_INTRO","GTAIV_MODS"};
    constexpr std::array optional{"LANG","LC_ALL","LC_CTYPE","TZ"};
    std::array<bool,required.size()> found{};
    std::array<bool,optional.size()> locale{};
#if defined(__APPLE__)
    char** variables=*_NSGetEnviron();
#else
    char** variables=::environ;
#endif
    if(!variables)return false;
    for(char** p=variables;*p;++p){
        const std::string_view item(*p);const auto equal=item.find('=');
        if(equal==std::string_view::npos)return false;
        const auto key=item.substr(0,equal);const auto val=item.substr(equal+1);
        bool match=false;
        for(size_t i=0;i<required.size();++i)if(key==required[i]){
            if(found[i])return false;
            found[i]=true;match=true;break;
        }
        if(!match)for(size_t i=0;i<optional.size();++i)if(key==optional[i]){
            if(locale[i]||val.size()>256)return false;
            locale[i]=true;match=true;break;
        }
        if(!match)return false;
    }
    for(bool seen:found)if(!seen)return false;
    return std::string_view(value("PATH"))=="/usr/bin:/bin";
}
// No credentials, normal LAN env, trainer, external mods or save-sync flags.
// The root and each child must be an actual owner-only directory with no prior files.
// Only static diagnostic codes are returned; never print local paths,
// account details or any environment values.
inline const char* probe_failure() noexcept {
    try {
        if(!exact_probe_env())return "unexpected-probe-environment";
        if(std::string_view(value("LLMP_COMMUNITY_PROFILE_PROBE"))!="1")return "probe-mode";
        fs::path root(value("LLMP_COMMUNITY_ISOLATED_ROOT"));
        if(!private_canonical_dir(root))return "root-path-owner-mode";
        if(root.parent_path().filename()!="community-sessions"||!uuid_name(root.filename().string()))
            return "root-name";
        if(!private_canonical_dir(root.parent_path()))return "parent-path-owner-mode";
        constexpr std::array keys{"XDG_DATA_HOME","HOME","TMPDIR","XDG_CONFIG_HOME","XDG_CACHE_HOME"};
        constexpr std::array leaves{"data","home","tmp","config","cache"};
        for(size_t i=0;i<keys.size();++i){
            const auto leaf=root/leaves[i];
            if(leaf!=fs::path(value(keys[i])))return keys[i]; // static key only
            if(!private_canonical_dir(leaf))return "leaf-path-owner-mode";
            if(!empty_dir(leaf))return "leaf-not-empty";
        }
        std::error_code ec;
        size_t count=0;
        for(fs::directory_iterator it(root,ec),end; !ec&&it!=end;it.increment(ec))++count;
        if(ec||count!=leaves.size())return "root-layout";
        for(const auto* k:{"GTAIV_SAVE_SYNC","GTAIV_ACHIEVEMENTS","GTAIV_STEAM_ACHIEVEMENTS",
                           "GTAIV_TRAINER","GTAIV_CONTINUE","GTAIV_SKIP_INTRO","GTAIV_MODS"})
            if(std::string_view(value(k))!="0")return k;
        return nullptr;
    } catch(...) {return "profile-probe-exception";}
}
inline bool valid_probe_environment() noexcept {return probe_failure()==nullptr;}
// Called at the very first line of the pinned upstream main. Return a result
// before launching native app UI, writing logs, syncing cloud saves, or entering
// any game code. Even a valid probe is NOT authorization for a Community launch.
enum class Startup { Normal, ProbePassed, Refused };
inline Startup startup(int argc,char** argv) noexcept {
    bool probe=false;
    for(int i=1;i<argc;++i)if(std::string_view(argv[i])=="--llmp-community-profile-probe")probe=true;
    if(!requested()&&!probe)return Startup::Normal;
    if(argc==2&&std::string_view(argv[1])=="--llmp-community-profile-probe"&&valid_probe_environment())
        return Startup::ProbePassed;
    return Startup::Refused;
}
}
