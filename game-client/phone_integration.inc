void handle_phone() {
  auto& s=session();
  auto mode=s.status().mode;
  phone::set_role(mode==net::Mode::Hosting ? phone::Role::Host :
    mode==net::Mode::Idle ? phone::Role::None : phone::Role::Joiner);
  if(auto why=episode_sync::take_refusal()) {
    if(mode!=net::Mode::Idle) s.leave();
    phone::notify(*why);
    return;
  }
  if(auto req=phone::poll()) {
    switch(req->action) {
      case phone::Action::Host:
        if(mode==net::Mode::Idle) {
          if(s.host(g_cfg.port,g_cfg.name,g_cfg.bind_address)) phone::notify("LibertyLink LAN hosting. Friends use F11.");
          else phone::notify(s.status().last_error);
        }
        break;
      case phone::Action::Join:
        phone::notify("Set JoinAddress using LibertyLink before launching; then press F11."); break;
      case phone::Action::Leave: if(mode!=net::Mode::Idle) s.leave(); break;
      case phone::Action::GoToHost: go_to_host(); break;
      case phone::Action::SaveLogs: save_logs(); break;
      case phone::Action::Invade: phone::notify("Invasions disabled in LibertyLink LAN."); break;
    }
  }
}
