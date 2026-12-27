# Příběhový co-op: kontrola připravenosti a akceptace

Toto je testovací kontrakt pro dvojici odpovídajících sestavení Mac/Windows, nikoli návod ke spuštění nebo potvrzení funkční kampaně. Rozlišuje zálohu, skutečnou izolaci zápisů a ověřené pokračování příběhu. Východiskem je audit zdroje `9c4d0a0`; před testem musí být znovu ověřen přesný aktuální kandidát. Community není součástí tohoto testu.

## 1. Před startem (`PREFLIGHT_READY`)

- [ ] Oba balíčky mají stejný přesný commit, ověřený build/receipt a podporovanou skutečnou verzi hry. Mac: Liberty Pro Max 1.0.8.0; Windows: Steam Complete Edition 1.2.0.59, pokud dané sestavení skutečně tuto verzi podporuje.
- [ ] Oba stroje mají oddělené dočasné testovací účty/profily, bez původních savů (Windows samostatný standardní uživatel/SID; Mac samostatný testovací dataroot/účet).
- [ ] Vypnutí cloudového ukládání na obou testovacích profilech je doložené, včetně Rockstar Games Launcheru podle dostupného nastavení. Samostatně evidovat `backup_verified` (záloha není izolace).
- [ ] Je dohodnutý plán pozorování skutečných souborových operací hry a jejího launcheru v testovacím profilu. Původní profily se nepoužívají, nepřenášejí ani neupravují. Případné soukromé před/po manifesty původních savů pouze po zvláštní koordinaci a schválení vlastníka; bez exportu savů, cest či osobních údajů.

Chybí-li údaj, jde o NO-GO pro příběhový test. Stav `PREFLIGHT_READY` sám neopravňuje ke změně profilů, spuštění hry ani aktivaci experimentálních voleb.

**Současné omezení:** Mac guest používá kopii podporovaných slotů, oddělený dataroot a vypnutí save sync; před startem ověřuje adresář/kopii. Nejde o OS sandbox. Windows běžný PLAY u hostitele i připojeného hráče vytváří ověřený snapshot savů, ale připravená guest kopie není použita jako skutečný herní profil. Běžný účet tudíž není vhodný pro ověření izolace. Dosud provedené syntetické kontroly nenahrazují skutečné NTFS a modded herní I/O.

## 2. Po připojení (`STORY_RUN_READY`)

- [ ] Skutečně běžící moduly na obou strojích mají ověřený kandidát a účinné schválené příběhové volby. Běžná launcher volba sdíleného světa není důkazem příběhových voleb; předání prostředí přes Steam/Rockstar nemusí nastat. Technické volby se v tomto kroku pouze pozorují a evidují, nikoli aktivují.
- [ ] Host má aktuální roli, guest F10 (Relace/Hráči) ukazuje aktivní místní ochranu příběhu / neověřené savy. Žádné vypnuto, neověřené hooky, čekání nebo konflikt; shoda kandidáta a epochy. Ochrana je omezená na herní eligibility a detekci nezávislého startu, ne všechny zápisy do savů.
- [ ] Je naplánován kontrolovaný průchod v obou směrech hostování. Jakýkoli experimentální režim nebo samostatný diagnostický build vyžaduje samostatné předchozí schválení.

Bez skutečně ověřených příběhových voleb a aktuální role je test příběhu NO-GO. Běžný LAN postup tímto kontraktem neměníme.

## 3. Pozorování běhu

Uložte pouze výsledek PASS/FAIL/BLOCKED a stručný bezpečný popis pozorování, nikoli soukromé soubory nebo raw logy.

| Kontrola | Podmínka PASS |
| --- | --- |
| `world_visible` | Oba na obrazovkách vidí stejné relevantní NPC, auta a svět. Síťový ACK nestačí. |
| `mission_attempt_match` | Host běžně spustí časnou misi, oba vidí aktuální cíl, NPC a stejný pokus. Guest nespouští vlastní misi. |
| `guest_seat/action_observed` | Stejné skutečné sedadlo, pohyb a povolené interakce potvrzené na obou obrazovkách. |
| `fail_retry_new_attempt` | Přirozené selhání/retry, nový skutečný pokus a odstranění zastaralých markerů, hitů a výsledků. |
| `reconnect_current_epoch` | Guest se po výpadku vrátí do aktuálního pokusu a stavu, nikoli do starého. |
| `isolated_io` | Skutečný proces/identita a kompletní sledování herní/launcher relace dokládají přístup k určenému testovacímu profilu; žádné zápisy do původních profilů. |

Mac případný zvlášť schválený save audit `guest-tree-fd` je podpůrný per-event důkaz. `outside-expected` nebo `unverified` blokuje akceptaci; nepřítomnost auditního řádku nic neprokazuje. Na Windows čistá baseline podle příručky `tools/windows-community-acceptance` vylučuje ASI, proto není důkazem modded hry. Vyžaduje se nezávislé schválené pozorování modded procesu a jeho launcheru. Neobcházet omezení přes ruční přesměrování Documents. Žádný trainer, force-save ani teleport.

Lokální anonymizovaný výpis [LAN QA](LAN-QA-LOCAL-SUMMARY.md) může pomoci zjistit mezery synchronizace, ale neposkytuje důkaz izolace, vykreslení či progression.

## 4. Akceptace (`VERIFIED_THIS_MISSION`)

Pouze pokud prošly všechny předcházející kontroly a přirozeně úspěšný pokus má současně:

- aktuální host-only výsledek stejného pokusu; engine audit `native-requested`, `native-busy`, `engine-reported-success` je podpůrné pozorování, nikoli důkaz trvalého zápisu;
- skutečnou změnu pouze hostova testovacího slotu a běžný reload, který prokáže očekávaný postup právě jednou;
- guest bez vlastní hostovy story odměny nebo postupu, bez převzetí hostova savu a po reconnectu v aktuálním pokusu;
- I/O izolaci obou testovacích profilů a žádné potvrzené změny původních profilů.

`unverified-incomplete`, neprovedený reload nebo nejasný I/O trace = BLOCKED; zápis do původního profilu = FAIL. Jeden ověřený průchod není 1.0. Každý podporovaný typ mise musí projít i v opačném směru hostování, čistě i s poruchou a s bezpečnou obnovou.

## Syntetické příklady (nejsou výsledky živé hry)

| Vstup | Verdikt |
| --- | --- |
| Stejný commit, záloha a guest draft; chybí samostatný Windows účet/cloud důkaz | NO-GO |
| Oddělené účty a cloud off, volby jen v launcheru, F10 pending | Příprava může být připravena, STORY_RUN NO-GO |
| Oba gate ready a aktuální role, zálohy jsou; chybí kompletní I/O trace | Pozorování mechanik v disposable relaci, save acceptance BLOCKED |
| Host completion a engine-reported-success, reload neproveden | BLOCKED progression |
| Reload prokáže host progres, ale guest original-profile write nebo neznámý trace | FAIL isolation, případně BLOCKED při neznámém trace; mise nepřijata |
| Veškeré uvedené důkazy i reload přesně jednou, fail/retry/reconnect, izolace obou | VERIFIED_THIS_MISSION (nikoli plošný PASS) |

Zdrojové odkazy pro audit: `desktop/macos/LibertyLink.swift:756,769,835–853,872,909–916`, `desktop/macos/MacSaveProtection.swift:84–103,180–258`, `desktop/windows/Program.cs:334–425`, `desktop/windows/WindowsGuestSession.cs:29–41`, `desktop/windows/GameInstall.cs:242`, `game-adapters/liberty-pro-max/llmp_qa_flags.h:17–20`, `llmp_native_net.h:2246–2290,3100`, `llmp_menu.h:28–39,859–868`, `tools/patch_macos_save_audit.py`, `docs/story-save-path-audit.md`, `docs/story-result-save-acceptance.md`, `docs/TWO-DEVICE-QA.md`, `tools/windows-community-acceptance/README.md`. Ověření syntetických fixture není živý herní test.
