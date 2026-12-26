#pragma once
// SPDX-License-Identifier: GPL-3.0-only
// Test-process import preflight only. No native hooks or save isolation claim.
#include <array>
#include <cstdint>
#include <string_view>
namespace llmp_guest_import_policy {
inline constexpr std::array<const char*,5> names={
 "SHGetFolderPathW","SHGetFolderPathA","SHGetSpecialFolderPathW","SHGetSpecialFolderPathA","SHGetKnownFolderPath"
};
inline constexpr std::array<const char*,15> other_names={
 "SHGetFolderLocation","SHGetSpecialFolderLocation","SHGetKnownFolderIDList","SHGetKnownFolderItem",
 "SHGetPathFromIDListA","SHGetPathFromIDListW","SHGetPathFromIDListEx","SHGetFolderPathEx",
 "SHGetFolderPathAndSubDirA","SHGetFolderPathAndSubDirW","GetUserProfileDirectoryA","GetUserProfileDirectoryW",
 "GetProfilesDirectoryA","GetProfilesDirectoryW","SHGetSpecialFolderPath"
};
inline char lower(char c){return c>='A'&&c<='Z'?char(c-'A'+'a'):c;}
inline bool equal_module(std::string_view a,std::string_view b){
 if(a.size()!=b.size())return false;
 for(size_t i=0;i<a.size();++i)if(lower(a[i])!=lower(b[i]))return false;
 return true;
}
inline bool starts_module(std::string_view a,std::string_view prefix){
 return a.size()>=prefix.size()&&equal_module(a.substr(0,prefix.size()),prefix);
}
inline bool supported_module(std::string_view module){
 return equal_module(module,"shell32.dll")||equal_module(module,"shfolder.dll");
}
inline bool shell_alias(std::string_view module){
 return starts_module(module,"api-ms-win-shell-")||starts_module(module,"ext-ms-win-shell-");
}
enum class ImportAction {Ignore,Patch,Unsupported};
inline ImportAction classify(std::string_view module,std::string_view api){
 for(auto name:names)if(api==name)return supported_module(module)?ImportAction::Patch:ImportAction::Unsupported;
 for(auto name:other_names)if(api==name)return ImportAction::Unsupported;
 return ImportAction::Ignore;
}
inline bool descriptor_supported(std::string_view module,bool named_thunks){
 // An API-set can resolve to its host via the loader; we do not assume that
 // its import pointer is a patchable direct shell32/shfolder named thunk.
 return named_thunks&&!shell_alias(module);
}
inline bool import_table_supported(uint32_t delay_rva,uint32_t delay_size){return !delay_rva&&!delay_size;}
} // namespace llmp_guest_import_policy
