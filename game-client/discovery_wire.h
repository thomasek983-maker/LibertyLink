#pragma once
#include <array>
#include <cstdint>
#include <cstring>
#include <string_view>
#include <algorithm>
namespace llmp {
constexpr unsigned discovery_port=27889;
constexpr size_t query_size=24, reply_size=52;
inline bool is_query(const char* b, size_t n) {
  return n==query_size && std::memcmp(b,"LLMPQ001",8)==0;
}
inline std::array<char,reply_size> response(const char* q, unsigned port, unsigned count, std::string_view name) {
  std::array<char,reply_size> r{};
  std::memcpy(r.data(),"LLMPR001",8);
  std::memcpy(r.data()+8,q+8,16);
  r[24]=static_cast<char>(port>>8); r[25]=static_cast<char>(port&255);
  r[26]=static_cast<char>(std::min(count,4u)); r[27]=4;
  for(size_t i=0;i<std::min(name.size(),size_t(23));++i) {
    unsigned char c=name[i]; r[28+i]=(c>=32 && c<=126)?static_cast<char>(c):'_';
  }
  return r;
}
inline bool local_ipv4(uint32_t ip) {
  return (ip>>24)==10 || (ip>>24)==127 || (ip>>20)==0xac1 || (ip>>16)==0xc0a8 || (ip>>16)==0xa9fe;
}
}
