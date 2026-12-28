// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <array>
#include <cstddef>
#include <utility>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace llct1 {
constexpr std::size_t preview_descriptor_size=64;
constexpr std::uint64_t preview_window_ms=5*60*1000;
struct PreviewDescriptor {
    std::string pipe;
    std::uint32_t launcher_pid{};
    std::uint64_t launcher_created{};
    std::uint64_t deadline{};
};
inline std::uint64_t preview_le(std::span<const std::uint8_t> bytes) noexcept {
    std::uint64_t value=0;
    for(std::size_t i=0;i<bytes.size();++i)value|=std::uint64_t(bytes[i])<<(8*i);
    return value;
}
// Fixed little-endian descriptor. No credentials, account/session ID,
// game settings or native write commands cross this discovery channel.
inline std::optional<PreviewDescriptor> decode_preview_descriptor(std::span<const std::uint8_t> b,std::uint64_t now) {
    if(b.size()!=preview_descriptor_size||b[0]!='L'||b[1]!='C'||b[2]!='P'||b[3]!='1'||b[62]||b[63])return {};
    const auto pid=preview_le(b.subspan(4,4)),created=preview_le(b.subspan(8,8)),deadline=preview_le(b.subspan(16,8));
    if(!pid||!created||deadline<=now||deadline-now>preview_window_ms)return {};
    const std::string_view pipe(reinterpret_cast<const char*>(b.data()+24),38);
    if(!pipe.starts_with("llct1-"))return {};
    for(char ch:pipe.substr(6))if(!((ch>='0'&&ch<='9')||(ch>='a'&&ch<='f')))return {};
    return PreviewDescriptor{std::string(pipe),std::uint32_t(pid),created,deadline};
}
}
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <cstring>
namespace llct1 {
inline constexpr wchar_t preview_mapping_name[]=L"Local\\LibertyLink-Community-Preview-v1";
struct PreviewDiscovery {
    bool requested=false;
    std::optional<PreviewDescriptor> descriptor;
};
inline bool preview_launcher_live(const PreviewDescriptor& value) noexcept {
    if(value.deadline<=GetTickCount64())return false;
    DWORD current_session=0,launcher_session=0;
    if(!ProcessIdToSessionId(GetCurrentProcessId(),&current_session)||
       !ProcessIdToSessionId(value.launcher_pid,&launcher_session)||current_session!=launcher_session)return false;
    HANDLE process=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION|SYNCHRONIZE,FALSE,value.launcher_pid);
    if(!process)return false;
    FILETIME created{},exited{},kernel{},user{};
    const bool live=WaitForSingleObject(process,0)==WAIT_TIMEOUT&&
      GetProcessTimes(process,&created,&exited,&kernel,&user)!=0&&
      ((std::uint64_t(created.dwHighDateTime)<<32)|created.dwLowDateTime)==value.launcher_created;
    CloseHandle(process);
    return live;
}
// Read once at game startup. The launcher creates this mapping BEFORE asking
// the legitimate installed launcher/Steam to start GTA. Different launch
// parents and already-running Steam/Rockstar do not affect discovery.
// A present but invalid mapping never falls back to LAN or the trainer.
inline PreviewDiscovery discover_preview() {
    HANDLE mapping=OpenFileMappingW(FILE_MAP_READ,FALSE,preview_mapping_name);
    if(!mapping)return {GetLastError()!=ERROR_FILE_NOT_FOUND,{}};
    std::array<std::uint8_t,preview_descriptor_size> bytes{};
    const void* view=MapViewOfFile(mapping,FILE_MAP_READ,0,0,bytes.size());
    if(view){std::memcpy(bytes.data(),view,bytes.size());UnmapViewOfFile(view);}
    CloseHandle(mapping);
    if(!view)return {true,{}};
    auto descriptor=decode_preview_descriptor(bytes,GetTickCount64());
    if(!descriptor||!preview_launcher_live(*descriptor))return {true,{}};
    return {true,std::move(descriptor)};
}
}
#endif
