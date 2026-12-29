// SPDX-License-Identifier: GPL-3.0-only
// Script natives by hash through pinned Liberty Pro Max. Out and text arguments
// are copied through the trainer's own guest memory; no Windows ABI is used.
// Included by the adapter only. Cars: may_create_cars stays false here until
// CREATE_CAR is proven on this engine (known allocator crash), so a remote car
// is a clean "failed to create", never an attempt.
class LLMPMacNativeHost final:public gciv::NativeHost {
  static constexpr uint32_t TextArea=0x6000,TextSize=128,TextSlots=16;
  uint32_t text_=0;
  template<size_t... I>static uint32_t dispatch(uint32_t hash,const uint32_t* w,std::index_sequence<I...>){return N(hash,{w[I]...});}
  template<size_t Count=0>static uint32_t fixed(uint32_t hash,const uint32_t* w,uint32_t count){
    if constexpr(Count<=12){return count==Count?dispatch(hash,w,std::make_index_sequence<Count>{}):fixed<Count+1>(hash,w,count);}
    else return 0;
  }
public:
  bool has(uint32_t hash)override{return g_c&&Strings()&&natives::Find(*g_c,hash)!=0;}
  uint32_t call(uint32_t hash,gciv::NativeArg* args,uint32_t count)override{
    using K=gciv::NativeArg::Kind;
    if(count>12)return 0;
    uint32_t words[12]{};uint32_t slot=0,at[12]{};
    for(uint32_t i=0;i<count;++i){
      auto& a=args[i];
      if(a.kind==K::Word)words[i]=a.word;
      else if(a.kind==K::Text){
        const uint32_t guest=g_strings+TextArea+(text_++%TextSlots)*TextSize;
        words[i]=PutString(guest,llmp_native::ui_text(static_cast<const char*>(a.data)),TextSize);
      }else{
        const uint32_t cells=(a.size+3)/4;
        if(slot+cells>8)return 0; // the scratch area has eight cells
        at[i]=slot;std::memcpy(GPtr(Out(int(slot))),a.data,a.size);words[i]=Out(int(slot));slot+=cells;
      }
    }
    const uint32_t result=fixed(hash,words,count);
    for(uint32_t i=0;i<count;++i)if(args[i].kind==K::Out)std::memcpy(args[i].data,GPtr(Out(int(at[i]))),args[i].size);
    return result;
  }
  void log(const char* line)override{WarnF("LLMP upstream: %s\n",line);}
};
llmp_native::UpstreamPlayers& LLMPUpstreamPlayers(){
  static LLMPMacNativeHost host;
  static const bool gates=[]{host.may_create_peds=true;host.may_create_cars=false;return true;}();(void)gates;
  static llmp_native::UpstreamPlayers players{host};return players;
}
