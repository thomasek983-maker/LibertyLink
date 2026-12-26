#pragma once
// SPDX-License-Identifier: GPL-3.0-only
// Experimental process-local Documents redirection for an isolated test
// executable's directly imported Shell APIs. No external process, account,
// registry, cloud settings, save files, or on-disk executable are modified.
// NOT wired to the GTA adapter: actual startup and complete I/O coverage
// remain unverified. Install/Remove require a quiesced single-thread caller.
#define NOMINMAX
#include <windows.h>
#include <shlobj.h>
#include <knownfolders.h>
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <cwchar>
#include <string>
#include <vector>
#include "windows_guest_import_policy.h"

namespace llmp_guest_folder {
namespace detail {
enum class Api:unsigned { PathW,PathA,SpecialW,SpecialA,Known,Count };
using PathW=HRESULT(WINAPI*)(HWND,int,HANDLE,DWORD,LPWSTR);
using PathA=HRESULT(WINAPI*)(HWND,int,HANDLE,DWORD,LPSTR);
using SpecialW=BOOL(WINAPI*)(HWND,LPWSTR,int,BOOL);
using SpecialA=BOOL(WINAPI*)(HWND,LPSTR,int,BOOL);
using Known=HRESULT(WINAPI*)(REFKNOWNFOLDERID,DWORD,HANDLE,PWSTR*);
struct Patch {void** slot; void* original; void* replacement;};
inline std::wstring docs;
inline std::string ansi;
inline std::array<void*,static_cast<unsigned>(Api::Count)> originals{};
inline std::vector<Patch> installed;
inline bool is_documents(int csidl){return (csidl&0xff)==CSIDL_PERSONAL;}
inline bool known_flags(DWORD flags){
 return (flags&~(KF_FLAG_CREATE|KF_FLAG_DONT_VERIFY|KF_FLAG_NO_ALIAS))==0;
}
inline bool csidl_flags(int csidl){
 return (csidl&~(0xff|CSIDL_FLAG_CREATE|CSIDL_FLAG_DONT_VERIFY))==0;
}
template<class T> T original(Api api){return reinterpret_cast<T>(originals[static_cast<unsigned>(api)]);}
inline HRESULT WINAPI path_w(HWND hwnd,int csidl,HANDLE token,DWORD flags,LPWSTR result){
 auto orig=original<PathW>(Api::PathW);
 if(!is_documents(csidl))return orig?orig(hwnd,csidl,token,flags,result):E_FAIL;
 if(!result||token!=nullptr||flags!=SHGFP_TYPE_CURRENT||!csidl_flags(csidl))return E_INVALIDARG;
 std::copy(docs.cbegin(),docs.cend(),result);result[docs.size()]=L'\0';return S_OK;
}
inline HRESULT WINAPI path_a(HWND hwnd,int csidl,HANDLE token,DWORD flags,LPSTR result){
 auto orig=original<PathA>(Api::PathA);
 if(!is_documents(csidl))return orig?orig(hwnd,csidl,token,flags,result):E_FAIL;
 if(!result||token!=nullptr||flags!=SHGFP_TYPE_CURRENT||!csidl_flags(csidl))return E_INVALIDARG;
 std::copy(ansi.cbegin(),ansi.cend(),result);result[ansi.size()]='\0';return S_OK;
}
inline BOOL WINAPI special_w(HWND hwnd,LPWSTR result,int csidl,BOOL create){
 auto orig=original<SpecialW>(Api::SpecialW);
 if(!is_documents(csidl))return orig?orig(hwnd,result,csidl,create):FALSE;
 if(!result||!csidl_flags(csidl)){SetLastError(ERROR_INVALID_PARAMETER);return FALSE;}
 std::copy(docs.cbegin(),docs.cend(),result);result[docs.size()]=L'\0';return TRUE;
}
inline BOOL WINAPI special_a(HWND hwnd,LPSTR result,int csidl,BOOL create){
 auto orig=original<SpecialA>(Api::SpecialA);
 if(!is_documents(csidl))return orig?orig(hwnd,result,csidl,create):FALSE;
 if(!result||!csidl_flags(csidl)){SetLastError(ERROR_INVALID_PARAMETER);return FALSE;}
 std::copy(ansi.cbegin(),ansi.cend(),result);result[ansi.size()]='\0';return TRUE;
}
inline HRESULT WINAPI known(REFKNOWNFOLDERID id,DWORD flags,HANDLE token,PWSTR* result){
 auto orig=original<Known>(Api::Known);
 if(!IsEqualGUID(id,FOLDERID_Documents))return orig?orig(id,flags,token,result):E_FAIL;
 if(!result)return E_INVALIDARG;
 *result=nullptr;
 if(token!=nullptr||!known_flags(flags))return E_INVALIDARG;
 auto* copy=static_cast<PWSTR>(CoTaskMemAlloc((docs.size()+1)*sizeof(wchar_t)));
 if(!copy)return E_OUTOFMEMORY;
 std::copy(docs.cbegin(),docs.cend(),copy);copy[docs.size()]=L'\0';*result=copy;return S_OK;
}
inline constexpr auto names=llmp_guest_import_policy::names;
static_assert(names.size()==static_cast<unsigned>(Api::Count));
inline std::array<void*,static_cast<unsigned>(Api::Count)> replacements(){
 return {reinterpret_cast<void*>(&path_w),reinterpret_cast<void*>(&path_a),reinterpret_cast<void*>(&special_w),
         reinterpret_cast<void*>(&special_a),reinterpret_cast<void*>(&known)};
}
inline bool plain_local_directory(const std::wstring& path){
 if(path.size()<4||path.size()>=MAX_PATH||path[1]!=L':'||path[2]!=L'\\')return false;
 if(GetDriveTypeW(path.substr(0,3).c_str())!=DRIVE_FIXED)return false;
 std::array<wchar_t,MAX_PATH> buffer{};
 DWORD size=GetFullPathNameW(path.c_str(),static_cast<DWORD>(buffer.size()),buffer.data(),nullptr);
 if(!size||size>=buffer.size()||_wcsicmp(buffer.data(),path.c_str())!=0)return false;
 for(std::wstring cursor=path;;){
  DWORD a=GetFileAttributesW(cursor.c_str());
  if(a==INVALID_FILE_ATTRIBUTES||(a&FILE_ATTRIBUTE_DIRECTORY)==0||(a&FILE_ATTRIBUTE_REPARSE_POINT))return false;
  size_t end=cursor.find_last_of(L'\\');
  if(end==std::wstring::npos||end<3)return true;
  cursor.resize(end);
 }
}
inline bool write_slot(void** slot,void* expected,void* desired){
 DWORD old=0;
 if(!VirtualProtect(slot,sizeof(void*),PAGE_READWRITE,&old))return false;
 auto prev=InterlockedCompareExchangePointer(reinterpret_cast<PVOID volatile*>(slot),desired,expected);
 DWORD unused;
 bool restored=VirtualProtect(slot,sizeof(void*),old,&unused)!=FALSE;
 // If restoring page protection failed, attempt to revert exactly this change.
 if(!restored&&prev==expected){
  (void)InterlockedCompareExchangePointer(reinterpret_cast<PVOID volatile*>(slot),expected,desired);
  (void)VirtualProtect(slot,sizeof(void*),old,&unused);
 }
 return prev==expected&&restored;
}
inline bool rollback(std::vector<Patch>& patches){
 bool success=true;
 for(auto i=patches.rbegin();i!=patches.rend();++i)
  success=write_slot(i->slot,i->replacement,i->original)&&success;
 if(success)patches.clear();
 return success;
}
} // namespace detail

// Only touches the current executable's own loaded import address table.
// Candidate is tested independently; never use this result alone to mark a
// GTA guest session isolated. No child-process or dynamic import coverage.
inline bool install_for_test_process(const std::wstring& guest_documents){
 using namespace detail;
 if(!installed.empty()||!plain_local_directory(guest_documents))return false;
 std::array<char,MAX_PATH> acp{};
 BOOL replaced=FALSE;
 int bytes=WideCharToMultiByte(CP_ACP,WC_NO_BEST_FIT_CHARS,guest_documents.c_str(),-1,
                               acp.data(),static_cast<int>(acp.size()),nullptr,&replaced);
 if(!bytes||replaced)return false;
 auto* base=reinterpret_cast<unsigned char*>(GetModuleHandleW(nullptr));
 if(!base)return false;
 auto* dos=reinterpret_cast<IMAGE_DOS_HEADER*>(base);
 if(dos->e_magic!=IMAGE_DOS_SIGNATURE||dos->e_lfanew<64||dos->e_lfanew>0x100000)return false;
 auto* nt=reinterpret_cast<IMAGE_NT_HEADERS32*>(base+dos->e_lfanew);
 if(nt->Signature!=IMAGE_NT_SIGNATURE||nt->OptionalHeader.Magic!=IMAGE_NT_OPTIONAL_HDR32_MAGIC||
    nt->FileHeader.Machine!=IMAGE_FILE_MACHINE_I386||
    nt->FileHeader.SizeOfOptionalHeader<sizeof(IMAGE_OPTIONAL_HEADER32)||
    nt->OptionalHeader.NumberOfRvaAndSizes<=IMAGE_DIRECTORY_ENTRY_DELAY_IMPORT)return false;
 const auto& delay=nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_DELAY_IMPORT];
 if(!llmp_guest_import_policy::import_table_supported(delay.VirtualAddress,delay.Size))return false;
 const auto image=nt->OptionalHeader.SizeOfImage;
 auto inside=[&](uint32_t rva,size_t count){return count<=image&&rva<=image-count;};
 const auto& table=nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
 if(table.Size<sizeof(IMAGE_IMPORT_DESCRIPTOR)||!inside(table.VirtualAddress,table.Size))return false;
 auto str=[&](uint32_t rva)->const char*{
  if(!inside(rva,1))return nullptr;
  const auto* p=reinterpret_cast<const char*>(base+rva);
  return std::memchr(p,0,std::min<size_t>(image-rva,256))?p:nullptr;
 };
 const auto replace=replacements();
 std::array<void*,static_cast<unsigned>(Api::Count)> orig{};
 std::vector<Patch> pending;
 auto* desc=reinterpret_cast<IMAGE_IMPORT_DESCRIPTOR*>(base+table.VirtualAddress);
 bool descriptor_end=false;
 for(unsigned i=0;i<std::min<size_t>(table.Size/sizeof(*desc),512);++i){
  auto& d=desc[i];if(!d.Name){descriptor_end=true;break;}
  auto* dll=str(d.Name);if(!dll)return false;
  if(!llmp_guest_import_policy::descriptor_supported(dll,d.OriginalFirstThunk!=0&&d.FirstThunk!=0))return false;
  const bool supported=llmp_guest_import_policy::supported_module(dll);
  HMODULE module=supported?GetModuleHandleA(dll):nullptr;
  if(supported&&!module)return false;
  bool thunk_end=false;
  for(unsigned j=0;j<4096;++j){
   uint64_t name_rva=uint64_t(d.OriginalFirstThunk)+j*sizeof(IMAGE_THUNK_DATA32),iat_rva=uint64_t(d.FirstThunk)+j*sizeof(IMAGE_THUNK_DATA32);
   if(name_rva>UINT32_MAX||iat_rva>UINT32_MAX||!inside(uint32_t(name_rva),sizeof(IMAGE_THUNK_DATA32))||
       !inside(uint32_t(iat_rva),sizeof(IMAGE_THUNK_DATA32)))return false;
   auto name=reinterpret_cast<IMAGE_THUNK_DATA32*>(base+name_rva)->u1.AddressOfData;
   if(!name){thunk_end=true;break;}
   if(IMAGE_SNAP_BY_ORDINAL32(name)){
    if(supported)return false; // unknown Shell ordinal could be a folder API
    continue; // unrelated ordinal remains outside the explicit fixture scope
   }
   if(name>UINT32_MAX-2||!inside(name,2))return false;
   const char* imported=str(name+2);if(!imported)return false;
   const auto action=llmp_guest_import_policy::classify(dll,imported);
   if(action==llmp_guest_import_policy::ImportAction::Unsupported)return false;
   if(action!=llmp_guest_import_policy::ImportAction::Patch)continue;
   for(unsigned k=0;k<names.size();++k)if(std::strcmp(names[k],imported)==0){
    auto** slot=reinterpret_cast<void**>(&reinterpret_cast<IMAGE_THUNK_DATA32*>(base+iat_rva)->u1.Function);
    auto* expected=reinterpret_cast<void*>(GetProcAddress(module,imported));
    if(!expected||*slot!=expected||(orig[k]&&orig[k]!=expected))return false;
    orig[k]=expected;pending.push_back({slot,expected,replace[k]});
   }
  }
  if(!thunk_end)return false;
 }
 // No slot is written until every named descriptor has passed preflight.
 if(!descriptor_end||pending.empty())return false;
 docs=guest_documents;ansi=acp.data();originals=orig;
 for(auto& patch:pending){
  if(!write_slot(patch.slot,patch.original,patch.replacement)){
   // In the disposable fixture, an incomplete rollback is an immediate
   // fatal test failure. Never proceed as if redirection were installed.
   if(!rollback(installed))TerminateProcess(GetCurrentProcess(),86);
   return false;
  }
  installed.push_back(patch);
 }
 return true;
}
inline bool remove_from_test_process(){return detail::rollback(detail::installed);}
inline size_t direct_import_count(){return detail::installed.size();}
} // namespace llmp_guest_folder
