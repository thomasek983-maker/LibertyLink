# In-game multiplayer menu

Press F10 after the playable story world has loaded. Arrow keys move the selection, Enter confirms, Backspace goes back, and F10 closes the overlay. Choose Join configured server or select an actual discovered LAN server. Disconnect closes the UDP client and clears replica state during the subsequent game tick. Players are identified by their actual session peer ID (no player-name field in LLN3). RTT is derived from the acknowledged sequence's send time.

Host Game and Stop hosting send local, token-scoped commands to the running desktop launcher, which starts/stops the real bundled server on the network interface selected before launching. The game attempts to connect; only the real relay acknowledgment confirms a connection. Friends can copy the current session IP:port via the launcher's clipboard. Keep the desktop launcher running. The menu includes vehicle replication settings (change while disconnected). No public/global directory, friend accounts, invitation service, or voice chat is implemented.

The native draw calls and user experience in the actual game still need verification on both platforms. This is not a fix confirmation for the reported Windows loading hang. The startup gate stays in place. Mac now also requires explicit F10 / Join.
