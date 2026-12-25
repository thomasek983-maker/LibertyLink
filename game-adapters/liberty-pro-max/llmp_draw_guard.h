#pragma once
// SPDX-License-Identifier: GPL-3.0-only
// Pinned GTA IV 1.0.8.0 Mac draw-record copy. Do not repair general CRT calls.
#include <cstdint>
namespace llmp_draw_guard {
constexpr uint32_t return_site=0x0086328Bu, record_size=0x370u, guest_page=0x1000u;
template<class WritablePage> bool substitute(bool lan,uint32_t caller,uint32_t dst,uint32_t src,uint32_t size,uint64_t memory_size,WritablePage writable_page){
 if(!lan||caller!=return_site||src!=0||size!=record_size||dst<0x10000u)return false;
 const uint64_t end=uint64_t(dst)+uint64_t(size);
 if(end>memory_size||end>0x100000000ull)return false;
 for(uint64_t page=uint64_t(dst)&~uint64_t(guest_page-1);page<end;page+=guest_page)
  if(!writable_page(page))return false;
 return true;
}
}
