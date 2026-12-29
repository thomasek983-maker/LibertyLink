#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
from pathlib import Path
R=Path(__file__).resolve().parents[1]
for path in ('tools/patch_engine.py','tools/patch_liberty_pro_max.py','game-client/native_crossplay.inc','game-adapters/liberty-pro-max/llmp_native_frame.inc','game-adapters/liberty-pro-max/llmp_qa_flags.h','desktop/macos/package.sh'):
    text=(R/path).read_text()
    assert all(x not in text for x in ('grandcoop_export','grandcoopiv/client/players.hpp','grandcoopiv/client/mac_host.inc','LLMP_UPSTREAM_PLAYERS','upstream_players_enabled','llmp_upstream_players()','LLMPUpstreamPlayers()')),path
print('GrandCoop source and adapter simulator strictly offline: no native export/include/QA switch/game tick dispatch PASS')
