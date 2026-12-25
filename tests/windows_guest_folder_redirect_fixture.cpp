// SPDX-License-Identifier: GPL-3.0-only
// Run only in a dedicated Windows test process, no actual GTA game.
#include "../game-client/windows_guest_folder_redirect.h"
#include <cassert>
#include <cstdio>
int main(){
 wchar_t temp[MAX_PATH]{},guest[MAX_PATH]{},original[MAX_PATH]{},routed[MAX_PATH]{};
 assert(GetTempPathW(MAX_PATH,temp)>0);
 // A fresh temporary directory, never the existing Documents tree.
 assert(GetTempFileNameW(temp,L"LLG",0,guest));
 assert(DeleteFileW(guest));assert(CreateDirectoryW(guest,nullptr));
 assert(SUCCEEDED(SHGetFolderPathW(nullptr,CSIDL_PERSONAL,nullptr,SHGFP_TYPE_CURRENT,original)));
 assert(llmp_guest_folder::install_for_test_process(guest));
 assert(llmp_guest_folder::direct_import_count()>=3);
 assert(SUCCEEDED(SHGetFolderPathW(nullptr,CSIDL_PERSONAL,nullptr,SHGFP_TYPE_CURRENT,routed)));
 assert(_wcsicmp(routed,guest)==0&&_wcsicmp(routed,original)!=0);
 assert(SHGetSpecialFolderPathW(nullptr,routed,CSIDL_PERSONAL,FALSE));
 assert(_wcsicmp(routed,guest)==0);
 PWSTR known=nullptr;
 assert(SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Documents,0,nullptr,&known)));
 assert(known&&_wcsicmp(known,guest)==0);CoTaskMemFree(known);
 // Non-Documents paths still use the real API. Never open those paths.
 wchar_t unchanged[MAX_PATH]{};
 assert(SUCCEEDED(SHGetFolderPathW(nullptr,CSIDL_SYSTEM,nullptr,SHGFP_TYPE_CURRENT,unchanged)));
 assert(_wcsicmp(unchanged,guest)!=0);
 std::wstring proof=std::wstring(routed)+L"\\fixture-only.dat";
 HANDLE file=CreateFileW(proof.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
 assert(file!=INVALID_HANDLE_VALUE);DWORD written=0;
 assert(WriteFile(file,"guest-copy",10,&written,nullptr)&&written==10);CloseHandle(file);
 assert(llmp_guest_folder::remove_from_test_process());
 assert(llmp_guest_folder::direct_import_count()==0);
 assert(SUCCEEDED(SHGetFolderPathW(nullptr,CSIDL_PERSONAL,nullptr,SHGFP_TYPE_CURRENT,routed)));
 assert(_wcsicmp(routed,original)==0);
 assert(DeleteFileW(proof.c_str()));assert(RemoveDirectoryW(guest));
 std::puts("PASS: directly imported Shell Documents APIs routed to disposable directory and original API restored");
}
