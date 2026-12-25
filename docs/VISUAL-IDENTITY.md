# LibertyLink visual identity

An original Liberty City-inspired charcoal and amber theme. No Rockstar logo, font, music or artwork is redistributed. The LL lettermark is intentionally distinct.

| Role | RGB / Hex |
|---|---|
| Background | 22,23,25 / #161719 |
| Panel | 36,38,41 / #242629 |
| Accent and focus | 250,189,64 / #FABD40 |
| Selected row | 84,62,27 / #543E1B |
| Main text | 245,245,240 / #F5F5F0 |

Use bold native system type for the wordmark and headings, monospaced telemetry and readable native game typography for F4/F10. Keep controls keyboard-accessible, no indicator color alone, no screenshot assets or external font dependency. The two desktop launchers should show the same identity while preserving platform navigation. Use actual connection status text; never imply that experimental gameplay is verified.

This visual-only branch starts from the Windows HUD/trainer work; integrate into the release candidate together with Czech/English localization, server sequencing, crash isolation, trainer input fix and nickname protocol. Reconcile overlapping edits rather than replacing Tomáš's functional changes. Verify runtime rendering and menus at 1280×720 and larger, on both platforms, including F4/F10 and focus/disabled states.
