# Lokální souhrn LAN QA (bez odesílání logů)

Použijte stejnou ověřenou dvojici balíčků. Po krátkém testu vyberte sami textový log hostitele a hostujícího hráče z této relace. Skript nic nevyhledává, nic do hry nezapisuje a nepřistupuje na síť. Python 3.8+ (bez dalších balíčků):

```sh
python3 tools/summarize_lan_qa.py --host-log "host-test.txt" --guest-log "guest-test.txt"
```

Na Windows lze použít `py -3` místo `python3`. Jeden soubor je také možný, ale výsledek výslovně neprokazuje oboustranný test. Vyberte běžné textové soubory do 32 MiB; pouze aktuální přesné EN formáty `LLMP shared world`, `host world cut`, `guest verified` a `LLMP mirror rehearsal` se převádějí na omezené stavové kódy a čísla. Staré či neznámé formáty se nezobrazují. Výstup JSON neobsahuje názvy souborů, prefixy logů, časové značky, IP, účty, identifikátory hráčů, čísla revizí řezů, modely ani vzdálenost příkladu. Pokud potřebujete předat výsledek, zkontrolujte a sdílejte pouze tento souhrn soukromě, ne surové logy nebo herní data.

- `host_relay_ack` znamená potvrzení přenosu, nikoli viditelnost na druhé obrazovce. `omitted` označuje členy řezu mimo kontrakt; může zahrnovat i neověřenou vitalitu či sedadla. `outside_peds/cars` není jeho úplná dekompozice.
- `held_unverified` je držený řez bez aktuálního důkazu. `guest_current_partial` neznamená úplnou repliku. `guest_current_readback` je čtení lokálních záznamů, avšak ani `applied == offered` negarantuje vykreslení nebo svět bez duplicit. `density_request` neprokazuje skutečně změněnou hustotu.
- `mirror_rehearsal` měří pouze vzorkované snímky v jednom souvislém okně; `discarded_windows` a `unknown_ms` jsou výpadky důkazu, `gap_ms` mezera mezi úspěšnými ověřeními. Blok `seats_unconfirmed` značí chybějící ověření osazenstva vozidla; `native_readback_missing` nikoli důkaz o tom, co hráč vidí na monitoru.
- Ukazují se poslední validní řádky každého typu v každém výslovně vybraném souboru. Skript je z důvodu ochrany soukromí nedokáže přiřadit k jedné relaci pomocí identifikátorů či časů. Prázdný nebo neúplný souhrn je nedostatek důkazu, nikoliv chyba skrytá jako úspěch. Ani perfektní čísla nemění stav `rendered_world_unverified`.

Další krok je dvojice skutečných obrazovek v LAN: stejný pohyb, NPC, vozidla, řidič/spolujezdec, mapa a kontrolovaný reconnect. Nezapínejte ručně thinning, přebírání aut, law/damage nebo jiné experimentální příznaky. Uložené pozice ani Community nejsou tímto testem ověřené.

Syntetické offline testy: `python3 tests/test_summarize_lan_qa.py`.
