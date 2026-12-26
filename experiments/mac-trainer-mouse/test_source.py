#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Reproduce the exact old pinned mouse-button delivery and test the exact
transformed routing and DI quiesce code with an instrumented host facade.
No SDL hardware, actual Mac window, native game, nor production activation.
"""
import os
from pathlib import Path
import subprocess
import sys
import tempfile
from patch_runtime import PIN,patched_sources

repo=Path(sys.argv[1]).resolve()
assert subprocess.check_output(["git","-C",str(repo),"rev-parse","HEAD"],text=True).strip()==PIN
paths=["input_state.h","user32_input.cpp","dinput8.cpp","user32_window.cpp"]
old={p:subprocess.check_output(["git","-C",str(repo),"show",f"HEAD:src/runtime/hle/{p}"],text=True) for p in paths}
new=patched_sources(old)
def cut(s,a,b):
    return a+s.split(a,1)[1].split(b,1)[0]
button=cut(old["user32_window.cpp"],"    case SDL_EVENT_MOUSE_BUTTON_DOWN:","    case SDL_EVENT_MOUSE_WHEEL:")
assert "EmitRawInput(RawInput::MouseButton" in button and "SetKey(vk, down)" in button and "Post(h, msg, MouseKeys()" in button
di=cut(new["dinput8.cpp"],"bool QuiesceTrainerMouse(uint32_t hwnd) {","void OnRawInput(const RawInput& in)")
raw=cut(old["dinput8.cpp"],"void OnRawInput(const RawInput& in) {","#if defined(__APPLE__)")
bridge=cut(new["user32_input.cpp"],"std::atomic<RawInputSink> g_raw_sink","void EmitRawInput(")
routing=cut(new["user32_window.cpp"],"llmp_mouse_experiment::Capture g_trainer_capture;","}  // namespace\n\n// Source experiment API")
api=cut(new["user32_window.cpp"],"void TrainerMouseRequest(uint64_t epoch) {","void PumpHostEvents() {")
pump_source=cut(new["user32_window.cpp"],"void PumpHostEvents() {","uint32_t DcForWindow(")
assert "if(TrainerCaptureFilter(e))return;" in routing
assert "g_trainer_capture.begin(" in new["user32_window.cpp"] and "g_trainer_capture.end(" in new["user32_window.cpp"]
assert "SetTrainerMouseQuiesce(&OnRawInput,&QuiesceTrainerMouse)" in new["dinput8.cpp"]
s=r'''
#include "capture.h"
#include <atomic>
#include <cassert>
#include <cstring>
#include <deque>
#include <map>
#include <mutex>
#include <set>
#include <vector>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <initializer_list>
using namespace llmp_mouse_experiment;

enum {SDL_EVENT_MOUSE_BUTTON_DOWN=1,SDL_EVENT_MOUSE_BUTTON_UP,SDL_EVENT_MOUSE_MOTION,SDL_EVENT_MOUSE_WHEEL,
 SDL_EVENT_WINDOW_FOCUS_LOST,SDL_EVENT_WINDOW_MINIMIZED,SDL_EVENT_WINDOW_CLOSE_REQUESTED,SDL_EVENT_WINDOW_MOUSE_LEAVE,SDL_EVENT_QUIT,SDL_EVENT_KEY_DOWN,SDL_EVENT_KEY_UP,SDL_EVENT_WINDOW_FOCUS_GAINED};
enum {SDL_BUTTON_LEFT=1,SDL_BUTTON_MIDDLE,SDL_BUTTON_RIGHT,SDL_BUTTON_X1,SDL_BUTTON_X2};
constexpr uint32_t SDL_TOUCH_MOUSEID=0xffffffff,kTestPointer=0xD51D51;
enum {WM_MOUSEMOVE=0x200,WM_LBUTTONDOWN=0x201,WM_RBUTTONDOWN=0x204,WM_MBUTTONDOWN=0x207,WM_MOUSEWHEEL=0x20A,CS_DBLCLKS=8};
struct SDL_Event {int type=0;struct{uint32_t windowID=0,which=0;float xrel=0,yrel=0;}motion;
 struct{uint32_t windowID=0,which=0;uint8_t button=0,clicks=0;}button;
 struct{uint32_t windowID=0,which=0;}wheel;};
struct SDL_Window{uint32_t id;};struct Window{SDL_Window* sdl;uint32_t class_style=0;};
SDL_Window host{1},other{2};Window hostW{&host},otherW{&other};
SDL_Window* focus=&host;bool relative=true,freed=false,opt=true,mainThread=true,background=false;
uint32_t physical=0;uint64_t tick=1000;uint32_t g_focus=101,g_active=101,hostIdentity=101;
std::atomic<bool> g_pointer_freed{false};
std::atomic<uint8_t> g_key_down[256]{},g_key_toggled[256]{},g_key_pressed_since[256]{};
int g_mouse_x=0,g_mouse_y=0;
std::recursive_mutex g_mu;
struct Msg{uint32_t hwnd,msg;};struct Queue{std::deque<Msg> msgs;};std::map<int,Queue> g_queues;
struct ClientMap{int cw=1000,ch=500;};ClientMap size;
static uint64_t SDL_GetTicks(){return tick;}
static SDL_Window* SDL_GetKeyboardFocus(){return focus;}
static SDL_Window* SDL_GetMouseFocus(){return focus;}
static uint32_t SDL_GetWindowID(SDL_Window*w){return w->id;}
static uint32_t SDL_GetMouseState(void*,void*){return physical;}
static bool SDL_GetWindowRelativeMouseMode(SDL_Window*){return relative;}
static uint32_t HwndForSdl(uint32_t id){return id==1?hostIdentity:id==2?102:0;}
static Window* Win(uint32_t hwnd){return hwnd==hostIdentity?&hostW:hwnd==102?&otherW:nullptr;}
static ClientMap MapToClient(uint32_t){return size;}
static bool Background(){return background;}
static const char* Env(const char*){return nullptr;}
static bool OnMainThread(){return mainThread;}
static void (*g_host_event_sink)(const SDL_Event&)=nullptr;
static void FreePointer(uint32_t,bool b){g_pointer_freed=b;}
static void WindowOrigin(uint32_t,int*x,int*y){*x=*y=0;}
static uint32_t MouseKeys(){return 0;}
static uint32_t MkLparam(int,int){return 0;}
static void SetKey(uint8_t vk,bool d){g_key_down[vk]=d;g_key_pressed_since[vk]=d;g_key_toggled[vk]=d;}
static int wm=0,rawCount=0,keyboardDelivered=0;
static void Post(uint32_t hwnd,uint32_t msg,uint32_t,uint32_t){++wm;g_queues[0].msgs.push_back({hwnd,msg});}
struct RawInput{enum Kind{MouseX,MouseY,Wheel,MouseButton,Key};Kind kind;uint8_t code;int32_t value;uint32_t time_ms;};
using RawInputSink=void(*)(const RawInput&);
using TrainerMouseQuiesceSink=bool(*)(uint32_t);
namespace {
''' + bridge + r'''
namespace di {
struct InputDevice {bool keyboard=false;std::atomic<bool> absolute{false};int pad=-1;std::atomic<uint32_t> hwnd{101};int32_t axis[3]{};
 uint8_t buttons[8]{},keys[256]{};std::deque<uint32_t> buffer;bool overflow=false;};
std::set<InputDevice*> g_acquired;std::mutex g_mu;constexpr int DIMOFS_X=0,DIMOFS_Y=4,DIMOFS_Z=8,DIMOFS_BUTTON0=12;
void Record(InputDevice& d,uint32_t ofs,uint32_t data,uint32_t){d.buffer.push_back(ofs+data);}
''' + raw + di + r'''
}
static di::InputDevice mouse,keyboard,unrelated;
static void EmitRawInput(RawInput::Kind kind,uint8_t code,int32_t value){++rawCount;if(auto cb=g_raw_sink.load())cb({kind,code,value,0});}
static void HandleSdlEvent(const SDL_Event& e){
  switch(e.type){
''' + button + r'''
    case SDL_EVENT_KEY_DOWN:++keyboardDelivered;break;
    default:break;
  }
}
namespace {
''' + routing + r'''
}
''' + api + r'''
using Uint64=uint64_t;
static bool g_sdl_up=true;
static SDL_Window* SDL_GetWindowFromID(uint32_t id){return id==1?&host:id==2?&other:nullptr;}
static void InjectTestStall(){}static void UpdateFullscreenAll(){}
static void InjectTestFocus(){}static void InjectTestInput(){}static void InjectLiveInput(){}static void WatchdogHeartbeat(){}
static bool SDL_PollEvent(SDL_Event*){return false;}
''' + pump_source + r'''
static void press(uint32_t window,bool down,unsigned which=1){
 SDL_Event e{};e.type=down?SDL_EVENT_MOUSE_BUTTON_DOWN:SDL_EVENT_MOUSE_BUTTON_UP;e.button.windowID=window;e.button.button=uint8_t(which);
 if(down)physical|=1u<<(which-1);else physical&=~(1u<<(which-1));
 DeliverHostEvent(e);
}
static void move(float x,float y){SDL_Event e{};e.type=SDL_EVENT_MOUSE_MOTION;e.motion.windowID=1;e.motion.xrel=x;e.motion.yrel=y;DeliverHostEvent(e);}
static void begin(){g_trainer_capture.begin(TrainerCaptureContext(),tick,TrainerCaptureQuiesce);}
static void end(){g_trainer_capture.end(TrainerCaptureContext(),tick,TrainerCaptureQuiesce);}
static void pump(){PumpHostEvents();}
int main(){
 unsetenv("LLMP_MAC_MOUSE_EXPERIMENT");TrainerMouseRequest(99);pump();assert(!TrainerMouseRead().ready);
 setenv("LLMP_MAC_MOUSE_EXPERIMENT","1",1);
 SetRawInputSink(&di::OnRawInput);SetTrainerMouseQuiesce(&di::OnRawInput,&di::QuiesceTrainerMouse);
 keyboard.keyboard=true;di::g_acquired={&mouse,&keyboard};
 // Old path genuinely wrote raw DI, virtual key and WM message before the
 // old script trainer could sample g_key_down. Prototype remains default off.
 press(1,true);assert(mouse.buttons[0]==0x80&&g_key_down[1]&&rawCount==1&&wm==1);
 TrainerMouseRequest(1);pump();assert(!TrainerMouseRead().ready); // held input cannot arm
 press(1,false);assert(!mouse.buttons[0]&&!g_key_down[1]&&rawCount==2&&wm==2);
 pump();assert(!TrainerMouseRead().ready); // queued actual releases not discarded
 g_queues.clear();keyboard.keys[7]=0x80;keyboard.buffer.push_back(77);g_key_down[65]=1;
 begin();press(1,true);press(1,false);end(); // old queued click in arming pump stays invisible
 assert(TrainerMouseRead().ready&&!TrainerMouseRead().down&&rawCount==2&&wm==2);
 assert(mouse.buffer.empty()&&keyboard.keys[7]==0x80&&keyboard.buffer.size()==1&&g_key_down[65]);
 move(200,-100);auto at=TrainerMouseRead();assert(at.ready&&at.x>.69f&&at.x<.71f&&at.y>.29f&&at.y<.31f);
 press(1,true);at=TrainerMouseRead();assert(at.ready&&at.down&&at.epoch==1);
 assert(!mouse.buttons[0]&&!g_key_down[1]&&rawCount==2&&wm==2);
 TrainerMouseRequest(0);assert(!TrainerMouseRead().ready);
 press(1,false);assert(rawCount==2&&wm==2);pump();assert(!TrainerMouseRead().ready);
 press(1,true);press(1,false);assert(rawCount==4&&wm==4);g_queues.clear();
 // Token 1 cannot be reused. A new scoped capture is invalidated by focus change.
 TrainerMouseRequest(1);pump();assert(!TrainerMouseRead().ready);
 TrainerMouseRequest(2);pump();assert(TrainerMouseRead().ready);
 press(1,true);SDL_Event lost{};lost.type=SDL_EVENT_WINDOW_FOCUS_LOST;DeliverHostEvent(lost);focus=&other;g_focus=g_active=102;
 assert(!TrainerMouseRead().ready);press(1,false);assert(rawCount==4&&wm==4);
 // Other window's input is untouched even during draining.
 press(2,true);press(2,false);assert(rawCount==6&&wm==6);g_queues.clear();
 focus=&host;g_focus=g_active=101;pump();
 TrainerMouseRequest(2);pump();assert(!TrainerMouseRead().ready);
 TrainerMouseRequest(3);pump();assert(TrainerMouseRead().ready);
 // DirectInput scope changes, lease expiry and render-size change revoke.
 unrelated.hwnd=102;di::g_acquired.insert(&unrelated);unrelated.buffer.push_back(88);
 assert(!TrainerMouseRead().ready&&unrelated.buffer.size()==1);di::g_acquired.erase(&unrelated);pump();
 TrainerMouseRequest(4);pump();assert(TrainerMouseRead().ready);tick+=251;
 assert(!TrainerMouseRead().ready);pump();TrainerMouseRequest(5);pump();assert(TrainerMouseRead().ready);
 size.cw++;assert(!TrainerMouseRead().ready);pump();
 // Raw input sink mismatch cannot establish an exclusive capture.
 SetRawInputSink(nullptr);TrainerMouseRequest(6);pump();assert(!TrainerMouseRead().ready);TrainerMouseRequest(0);
 // Unverified context refuses to start, same token cannot be reused.
 SetRawInputSink(&di::OnRawInput);relative=false;TrainerMouseRequest(7);pump();relative=true;
 TrainerMouseRequest(7);pump();assert(!TrainerMouseRead().ready);
 TrainerMouseRequest(8);pump();assert(TrainerMouseRead().ready);
 SDL_Event key{};key.type=SDL_EVENT_KEY_DOWN;DeliverHostEvent(key);assert(keyboardDelivered==1);
 TrainerMouseRequest(0);pump();assert(!TrainerMouseRead().ready);
 // No stale identity on a recreated HWND even if SDL numeric ID is reused.
 TrainerMouseRequest(9);pump();assert(TrainerMouseRead().ready);
 hostIdentity=g_focus=g_active=201;mouse.hwnd=201;pump();
 assert(!TrainerMouseRead().ready);
 const int oldRaw=rawCount;press(1,true);press(1,false);assert(rawCount==oldRaw+2);g_queues.clear();
 TrainerMouseRequest(10);pump();assert(TrainerMouseRead().ready);
 tick--;assert(!TrainerMouseRead().ready);pump();tick+=2;
 // A scoped callback refuses absolute and foreign input without clearing it.
 mouse.absolute=true;mouse.axis[0]=99;TrainerMouseRequest(11);pump();assert(!TrainerMouseRead().ready&&mouse.axis[0]==99);
 TrainerMouseRequest(0);mouse.absolute=false;
 TrainerMouseRequest(12);pump();assert(TrainerMouseRead().ready);
 // A lost host event reflected in physical state invalidates the sample.
 physical=1;assert(!TrainerMouseRead().ready);physical=0;pump();
 std::puts("old input leakage reproduced; exact opt-in source routing/DI scope fixture PASS");
}
'''
with tempfile.TemporaryDirectory() as d:
    src=Path(d)/"fixture.cpp";exe=Path(d)/"fixture";src.write_text(s)
    subprocess.run([os.getenv("CXX","c++"),"-std=c++20","-Wall","-Wextra","-Werror","-pthread","-I",str(Path(__file__).resolve().parent),str(src),"-o",str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
