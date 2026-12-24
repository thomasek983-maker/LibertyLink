// LibertyLink LAN-only integration for iv-coop v0.11.0 (MIT).
void llmp_discovery(const net::SessionStatus& status) {
  static SOCKET sock=INVALID_SOCKET;
  static DWORD last=0, retry=0;
  static bool winsock=false;
  if(status.mode!=net::Mode::Hosting) {
    if(sock!=INVALID_SOCKET) { closesocket(sock); sock=INVALID_SOCKET; }
    if(winsock) { WSACleanup(); winsock=false; }
    return;
  }
  const DWORD now=GetTickCount();
  if(sock==INVALID_SOCKET) {
    if(retry && now-retry<3000) return;
    retry=now;
    if(!winsock) { WSADATA w{}; if(WSAStartup(MAKEWORD(2,2),&w)!=0) return; winsock=true; }
    sock=socket(AF_INET,SOCK_DGRAM,IPPROTO_UDP);
    if(sock==INVALID_SOCKET) return;
    u_long nb=1; sockaddr_in addr{}; addr.sin_family=AF_INET;
    addr.sin_addr.s_addr=htonl(INADDR_ANY); addr.sin_port=htons(llmp::discovery_port);
    if(ioctlsocket(sock,FIONBIO,&nb)!=0 || bind(sock,reinterpret_cast<sockaddr*>(&addr),sizeof(addr))!=0) {
      closesocket(sock); sock=INVALID_SOCKET; log::warn("LLMP discovery unavailable; use direct IPv4"); return;
    }
  }
  if(now-last<50) return;
  last=now;
  for(int i=0;i<4;i++) {
    char query[64]; sockaddr_in peer{}; int len=sizeof(peer);
    int n=recvfrom(sock,query,sizeof(query),0,reinterpret_cast<sockaddr*>(&peer),&len);
    if(n==SOCKET_ERROR) { if(WSAGetLastError()==WSAEMSGSIZE) continue; break; }
    if(!llmp::local_ipv4(ntohl(peer.sin_addr.s_addr)) || !llmp::is_query(query,static_cast<size_t>(n))) continue;
    auto reply=llmp::response(query,status.port?status.port:g_cfg.port,static_cast<unsigned>(status.players.size()),g_cfg.name);
    sendto(sock,reply.data(),static_cast<int>(reply.size()),0,reinterpret_cast<sockaddr*>(&peer),len);
  }
}
void handle_hotkeys() {
  if(input::pressed_ctrl_shift('L',g_logs_key_down)) save_logs();
  poll_save_logs();
  const bool host_pressed=input::pressed(g_cfg.host_key,g_host_was_down);
  const bool join_pressed=input::pressed(g_cfg.join_key,g_join_was_down);
  auto& s=session();
  if(host_pressed || join_pressed) {
    if(s.status().mode!=net::Mode::Idle) s.leave();
    else if(host_pressed) {
      if(s.host(g_cfg.port,g_cfg.name,g_cfg.bind_address)) log::info("LibertyLink: host UDP {}",g_cfg.port);
      else log::error("LibertyLink: {}",s.status().last_error);
    } else {
      if(s.join(g_cfg.join_address,g_cfg.port,g_cfg.name)) log::info("LibertyLink: joining {}:{}",g_cfg.join_address,g_cfg.port);
      else log::error("LibertyLink: {}",s.status().last_error);
    }
  }
  llmp_discovery(s.status());
}
