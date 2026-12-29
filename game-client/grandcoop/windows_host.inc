// SPDX-License-Identifier: GPL-3.0-only
// Script natives by hash through the pinned iv-coop invoker. No address,
// offset or pool is used here. Included by native_crossplay.inc only.
class LLMPWindowsNativeHost final:public gciv::NativeHost {
public:
  bool has(uint32_t hash)override{return n::available()&&n::handler(hash)!=nullptr;}
  uint32_t call(uint32_t hash,gciv::NativeArg* args,uint32_t count)override{
    n::CallContext context{};
    auto* handler=reinterpret_cast<void(__cdecl*)(n::CallContext*)>(n::handler(hash));
    if(!handler||count*4>sizeof context.buf)return 0;
    context.args=context.result=context.buf;context.arg_count=int32_t(count);
    // 32-bit process: our own memory is directly visible to the native.
    for(uint32_t i=0;i<count;++i){
      const uint32_t word=args[i].kind==gciv::NativeArg::Kind::Word?args[i].word:uint32_t(reinterpret_cast<uintptr_t>(args[i].data));
      std::memcpy(context.buf+4*i,&word,4);
    }
    handler(&context);
    while(context.vec_fixup_count>0&&context.vec_fixup_count<=4){
      const auto& t=context.vec_tmp[--context.vec_fixup_count];
      if(context.vec_orig[context.vec_fixup_count])*context.vec_orig[context.vec_fixup_count]={t.x,t.y,t.z};
    }
    uint32_t result=0;std::memcpy(&result,context.buf,4);return result;
  }
  uint32_t free_memory_mb()override{
    MEMORYSTATUSEX status{};status.dwLength=sizeof status;
    return GlobalMemoryStatusEx(&status)?uint32_t(status.ullAvailVirtual>>20):0u; // unknown: no heavy models
  }
  void log(const char* line)override{log::info("LLMP upstream: {}",line);}
};
static llmp_native::UpstreamPlayers& llmp_upstream_players(){
  static LLMPWindowsNativeHost host;
  static const bool gates=[]{host.may_create_peds=host.may_create_cars=true;return true;}();(void)gates;
  static llmp_native::UpstreamPlayers players{host};return players;
}
