// SPDX-License-Identifier: GPL-3.0-only
// Portable test of the exact classifier used by the fixture-only IAT scanner.
#include "../game-client/windows_guest_import_policy.h"
#include <cassert>
#include <iostream>
using namespace llmp_guest_import_policy;
int main(){
 assert(supported_module("SHELL32.DLL")&&supported_module("ShFolder.dll"));
 assert(!supported_module("api-ms-win-shell-shellfolders-l1-1-0.dll"));
 assert(shell_alias("API-MS-WIN-SHELL-SHELLFOLDERS-L1-1-0.DLL"));
 assert(shell_alias("ext-ms-win-shell-shell32-l1-2-0.dll"));
 assert(descriptor_supported("shell32.dll",true));
 assert(!descriptor_supported("shell32.dll",false));
 assert(!descriptor_supported("kernel32.dll",false));
 assert(!descriptor_supported("api-ms-win-shell-shellfolders-l1-1-0.dll",true));
 assert(!descriptor_supported("ext-ms-win-shell-shell32-l1-2-0.dll",true));
 assert(import_table_supported(0,0)&&!import_table_supported(1,0)&&!import_table_supported(0,1)&&!import_table_supported(1,2));
 for(auto api:names){
  assert(classify("SHELL32.dll",api)==ImportAction::Patch);
  assert(classify("SHFolder.dll",api)==ImportAction::Patch);
  assert(classify("api-ms-win-shell-shellfolders-l1-1-0.dll",api)==ImportAction::Unsupported);
  assert(classify("unrelated.dll",api)==ImportAction::Unsupported);
 }
 for(auto api:other_names){
  assert(classify("shell32.dll",api)==ImportAction::Unsupported);
  assert(classify("userenv.dll",api)==ImportAction::Unsupported);
 }
 assert(classify("kernel32.dll","CreateFileW")==ImportAction::Ignore); // direct I/O intentionally not routed
 assert(classify("kernel32.dll","GetProcAddress")==ImportAction::Ignore); // dynamic coverage not claimed
 std::cout<<"Fixture import preflight: exact direct named Shell, alias/OFT/delay/unknown-module rejection PASS\n";
}
