// SPDX-License-Identifier: GPL-3.0-only
// Compiled to a disposable x86 DLL for static PE import tests only. Never load.
#define WIN32_LEAN_AND_ME
#define DIRECTINPUT_VERSION 0x0800
#include <windows.h>
#include <dinput.h>
extern "C" __declspec(dllexport) BOOL WINAPI LibertyLinkInputImportFixture() {
    // Volatile references force the linker import without invoking an API.
    auto volatile raw = &GetRawInputData;
    auto volatile cursor = &GetCursorPos;
    auto volatile input = &DirectInput8Create;
    return raw != nullptr && cursor != nullptr && input != nullptr;
}
