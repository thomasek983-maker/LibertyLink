#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Apply only to a separate clean exact pinned x86recomp checkout.
Never invoked by LibertyLink's production install/patch/build.
No LPM trainer caller is installed: explicit source review + integration required.
"""
from pathlib import Path
import subprocess
import sys

PIN="81f4bd71c2bf61ebb39fc3ec361c2be406ad91e3"
HERE=Path(__file__).resolve().parent
def once(s,a,b):
    if s.count(a)!=1:raise ValueError(f"unsupported exact runtime anchor {a!r}")
    return s.replace(a,b,1)

def patched_sources(source):
    input_h=source["input_state.h"]
    input_h=once(input_h,"void SetRawInputSink(RawInputSink sink);","""void SetRawInputSink(RawInputSink sink);
// Experimental scope adapter; tied to the exact registered raw-input sink.
using TrainerMouseQuiesceSink=bool (*)(uint32_t hwnd);
void SetTrainerMouseQuiesce(RawInputSink raw,TrainerMouseQuiesceSink sink);
bool TrainerMouseQuiesce(uint32_t hwnd);""")
    input_cpp=source["user32_input.cpp"]
    input_cpp=once(input_cpp,"std::atomic<RawInputSink> g_raw_sink{nullptr};","""std::atomic<RawInputSink> g_raw_sink{nullptr};
std::atomic<RawInputSink> g_trainer_raw_sink{nullptr};
std::atomic<TrainerMouseQuiesceSink> g_trainer_mouse_quiesce{nullptr};""")
    input_cpp=once(input_cpp,"void SetRawInputSink(RawInputSink sink) { g_raw_sink = sink; }","""void SetRawInputSink(RawInputSink sink) { g_raw_sink = sink; }
void SetTrainerMouseQuiesce(RawInputSink raw,TrainerMouseQuiesceSink sink) {
  g_trainer_mouse_quiesce=nullptr;
  g_trainer_raw_sink=raw;
  g_trainer_mouse_quiesce=sink;
}
bool TrainerMouseQuiesce(uint32_t hwnd) {
  const auto sink=g_trainer_mouse_quiesce.load();
  const auto raw=g_raw_sink.load();
  return hwnd&&sink&&raw&&raw==g_trainer_raw_sink.load()&&sink(hwnd);
}""")
    di=source["dinput8.cpp"]
    # Scope inspection uses the existing DI lock; make scope writers coherent
    # with it, also atomic for existing upstream reads outside that lock.
    di=once(di,"  uint32_t coop = 0;\n  uint32_t hwnd = 0;","  std::atomic<uint32_t> coop{0};\n  std::atomic<uint32_t> hwnd{0};")
    di=once(di,"  bool absolute = false;","  std::atomic<bool> absolute{false};")
    di=once(di,"  d->hwnd = Arg(c, 1);","  std::lock_guard<std::mutex> l(g_mu);\n  d->hwnd = Arg(c, 1);")
    di=once(di,"    case DIPROP_AXISMODE:\n      if (d->keyboard) return DIERR_UNSUPPORTED;\n      d->absolute = value == DIPROPAXISMODE_ABS;\n      return DI_OK;","    case DIPROP_AXISMODE: {\n      std::lock_guard<std::mutex> l(g_mu);\n      if (d->keyboard) return DIERR_UNSUPPORTED;\n      d->absolute = value == DIPROPAXISMODE_ABS;\n      return DI_OK;\n    }")
    di=once(di,"void OnRawInput(const RawInput& in) {","""// Do not flush any other device/window; reject absolute axes or held
// mouse state. Called with physical buttons released at arming; while
// captured, guest buttons must stay neutral, independent of physical state.
bool QuiesceTrainerMouse(uint32_t hwnd) {
  std::lock_guard<std::mutex> l(g_mu);
  bool scoped=false;
  for(InputDevice* d:g_acquired) {
    if(d->keyboard||d->pad>=0)continue;
    if(d->hwnd!=hwnd||d->absolute)return false;
    for(auto button:d->buttons)if(button)return false;
    scoped=true;
  }
  if(!scoped)return false;
  for(InputDevice* d:g_acquired) {
    if(d->keyboard||d->pad>=0)continue;
    std::memset(d->axis,0,sizeof d->axis);
    std::memset(d->buttons,0,sizeof d->buttons);
    d->buffer.clear();d->overflow=false;
  }
  return true;
}
void OnRawInput(const RawInput& in) {""")
    di=once(di,"  SetRawInputSink(&OnRawInput);","  SetRawInputSink(&OnRawInput);\n  SetTrainerMouseQuiesce(&OnRawInput,&QuiesceTrainerMouse);")
    w=source["user32_window.cpp"]
    w=once(w,'#include "runtime/hle/input_state.h"','#include "runtime/hle/input_state.h"\n#include "runtime/hle/llmp_mouse_experiment.h"')
    # Insert immediately before the real event routing and use only the host
    # pump, never the TEST_INPUT/INPUT_LIVE paths (which disqualify capture).
    w=once(w,"void DeliverHostEvent(const SDL_Event& e) {",'''llmp_mouse_experiment::Capture g_trainer_capture;
bool TrainerCaptureOptIn() {
  const char* e=std::getenv("LLMP_MAC_MOUSE_EXPERIMENT");
  return e&&std::strcmp(e,"1")==0&&!Background()&&!Env("TEST_INPUT")&&!Env("INPUT_LIVE");
}
llmp_mouse_experiment::Context TrainerCaptureContext() {
  llmp_mouse_experiment::Context c;
  SDL_Window* focus=SDL_GetKeyboardFocus();
  if(!focus)return c;
  const auto id=SDL_GetWindowID(focus);
  const auto hwnd=HwndForSdl(id);
  {
    std::lock_guard<std::recursive_mutex> l(g_mu);
    if(!hwnd||g_focus!=hwnd||g_active!=hwnd||!Win(hwnd)||Win(hwnd)->sdl!=focus)return c;
  }
  c.window=id;c.identity=hwnd;c.focused=true;
  c.physical=uint32_t(SDL_GetMouseState(nullptr,nullptr));
  const auto cm=MapToClient(hwnd);
  if(cm.cw<=0||cm.ch<=0)return c;
  c.width=uint32_t(cm.cw);c.height=uint32_t(cm.ch);
  c.eligible=TrainerCaptureOptIn()&&!g_host_event_sink&&!g_pointer_freed&&SDL_GetWindowRelativeMouseMode(focus)&&SDL_GetMouseFocus()==focus;
  return c;
}
bool TrainerCaptureQuiesce(uint32_t id) {
  const auto hwnd=HwndForSdl(id);
  if(!hwnd)return false;
  // Never discard a queued guest release: wait for all legacy mouse messages
  // of this window to be processed before opening the capture epoch.
  {
    std::lock_guard<std::recursive_mutex> l(g_mu);
    for(const auto& pair:g_queues)
      for(const auto& msg:pair.second.msgs)
        if(msg.hwnd==hwnd&&msg.msg>=WM_MOUSEMOVE&&msg.msg<=WM_MOUSEWHEEL)return false;
  }
  for(uint8_t vk:{uint8_t(1),uint8_t(2),uint8_t(4),uint8_t(5),uint8_t(6)})
    if(g_key_down[vk])return false;
  if(!TrainerMouseQuiesce(hwnd))return false;
  for(uint8_t vk:{uint8_t(1),uint8_t(2),uint8_t(4),uint8_t(5),uint8_t(6)}) {
    g_key_pressed_since[vk]=0;g_key_toggled[vk]=0;
  }
  return true;
}
bool TrainerCaptureFilter(const SDL_Event& e) {
  if(!g_trainer_capture.engaged())return false;
  using namespace llmp_mouse_experiment;
  if(e.type==SDL_EVENT_WINDOW_FOCUS_LOST||e.type==SDL_EVENT_WINDOW_MINIMIZED||
     e.type==SDL_EVENT_WINDOW_CLOSE_REQUESTED||e.type==SDL_EVENT_WINDOW_MOUSE_LEAVE||
     e.type==SDL_EVENT_QUIT)g_trainer_capture.revoke();
  Event v{};
  if(e.type==SDL_EVENT_MOUSE_MOTION) {
    v={Kind::Motion,e.motion.windowID,e.motion.xrel,e.motion.yrel,0,false,
       e.motion.which==SDL_TOUCH_MOUSEID||e.motion.which==kTestPointer};
  }else if(e.type==SDL_EVENT_MOUSE_BUTTON_DOWN||e.type==SDL_EVENT_MOUSE_BUTTON_UP) {
    v={Kind::Button,e.button.windowID,0,0,e.button.button,e.type==SDL_EVENT_MOUSE_BUTTON_DOWN,
       e.button.which==SDL_TOUCH_MOUSEID||e.button.which==kTestPointer};
  }else if(e.type==SDL_EVENT_MOUSE_WHEEL) {
    v={Kind::Wheel,e.wheel.windowID,0,0,0,false,e.wheel.which==SDL_TOUCH_MOUSEID};
  }else return false;
  v.identity=HwndForSdl(v.window);
  return g_trainer_capture.filter(v,TrainerCaptureContext(),SDL_GetTicks());
}
void DeliverHostEvent(const SDL_Event& e) {
  if(TrainerCaptureFilter(e))return;''')
    w=once(w,"void PumpHostEvents() {",'''// Source experiment API, main-thread only. A caller must use a fresh
// monotonically increasing open-epoch token and renew it while its F4
// presentation truly owns input; 0 immediately invalidates the snapshot.
void TrainerMouseRequest(uint64_t epoch) {
  if(!OnMainThread())return;
  if(!TrainerCaptureOptIn()){g_trainer_capture.revoke();return;}
  g_trainer_capture.request(epoch,SDL_GetTicks(),TrainerCaptureContext());
}
llmp_mouse_experiment::Snapshot TrainerMouseRead() {
  if(!OnMainThread()||!TrainerCaptureOptIn())return {};
  return g_trainer_capture.snapshot(TrainerCaptureContext(),SDL_GetTicks(),TrainerCaptureQuiesce);
}
void PumpHostEvents() {''')
    w=once(w,"  InjectTestStall();\n  SDL_Event e;","""  InjectTestStall();
  if(g_trainer_capture.engaged()) {
    if(auto id=g_trainer_capture.owner();id&&(!SDL_GetWindowFromID(id)||HwndForSdl(id)!=g_trainer_capture.identity()))g_trainer_capture.destroyed(id);
    g_trainer_capture.begin(TrainerCaptureContext(),SDL_GetTicks(),TrainerCaptureQuiesce);
  }
  SDL_Event e;""")
    w=once(w,"    DeliverHostEvent(e);\n  }","""    DeliverHostEvent(e);
  }
  if(g_trainer_capture.engaged())g_trainer_capture.end(TrainerCaptureContext(),SDL_GetTicks(),TrainerCaptureQuiesce);""")
    return {"input_state.h":input_h,"user32_input.cpp":input_cpp,"dinput8.cpp":di,"user32_window.cpp":w}

def patch(repo):
    if subprocess.check_output(["git","-C",str(repo),"rev-parse","HEAD"],text=True).strip()!=PIN:raise ValueError("wrong pinned runtime")
    if subprocess.check_output(["git","-C",str(repo),"status","--porcelain"],text=True).strip():raise ValueError("requires clean isolated checkout")
    directory=repo/"src/runtime/hle"
    paths=["input_state.h","user32_input.cpp","dinput8.cpp","user32_window.cpp"]
    out=patched_sources({name:(directory/name).read_text() for name in paths})
    header=directory/"llmp_mouse_experiment.h"
    if header.exists():raise ValueError("experiment already present")
    header.write_text((HERE/"capture.h").read_text()+'''
namespace recomp {
void TrainerMouseRequest(uint64_t epoch);
llmp_mouse_experiment::Snapshot TrainerMouseRead();
}
''')
    for name,text in out.items():(directory/name).write_text(text)
    print("Applied isolated mouse capture experiment; no LPM caller installed; not gameplay verified")
if __name__=="__main__":
    if len(sys.argv)!=2:raise SystemExit("usage: patch_runtime.py <clean pinned x86recomp checkout>")
    patch(Path(sys.argv[1]).resolve())
