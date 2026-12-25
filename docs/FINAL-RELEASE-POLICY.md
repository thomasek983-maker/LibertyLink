# Release policy – LibertyLink 1.0
Development CI builds Windows and Mac and uploads internal artifacts only. Linux remains manual opt-in. The existing RC5.1 tag and assets are historical and must not be changed. The previous one-off untested and Windows-repair publishers are removed from this development branch; their Git history remains.

No intermediate GitHub releases. The next public release is v1.0.0, after the integrated, exact source revision passes both platform builds, fixture regressions, actual Mac/Windows join (including reconnect, interiors, player rendering/vehicle sync and the observed crashes), actual Windows launcher button verification, host permissions, complete story mission and save persistence validation and requested modules. Compilation alone does not establish these acceptance criteria. Record tested versions/configurations, checksums, and evidence in the release checklist. The final publication step is a distinct, intentionally executed operation only after acceptance, targeting the tested immutable commit with verified assets.

Do not distribute proprietary game files, personal diagnostic logs, raw crash dumps or saved games.
