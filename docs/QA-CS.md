# LibertyLink: první skutečný test ve dvou (interní QA)

**Toto je interní ověřovací sestavení, nikoli vydání 1.0.** Windows a Mac musí
mít stejný přesný zdroj uvedený v `QA-SOURCE.txt`. Zelené buildy a síťové testy
ještě neznamenají, že jsou ověřené herní mise nebo veřejný Community server.

## Před spuštěním

- Použij vlastní legálně nainstalované GTA IV: ověřený Windows adaptér je pro
  Complete Edition 1.2.0.59, Mac adaptér pro 1.0.8.0 na Apple Silicon.
- Zvol oddělený dočasný herní profil a zkontroluj, že netestuješ na svém
  příběhovém savu ani na synchronizovaném cloudu. Windows místní snímek je
  **záloha, ne izolace**. Neměň běžný účet nebo cloud bez přezkoumání.
- Windows: otevři `LibertyLink-Dashboard.exe` nebo instalátor z ověřeného
  balíčku. Mac: rozbal aplikaci a připrav přesný nativní build z vlastní hry.
  V `Nastavení hry` ověř herní soubory a modul. Pokud kontrola neprojde,
  zastav se; neobcházej ověření ani zabezpečení systému.

## Opakování nepovedeného testu z 27. 12. (nejdřív toto)

Sdílený svět je teď zapnutý sám u obou hráčů. Nic se nepíše do souborů.

1. Oba nainstalujte balíčky ze stejného `QA-SOURCE.txt`. V logu hostitele (řádek
   `host world cut`) se má po chvíli objevit `sent seq=` s číslem větším než 0. Na Macu je potřeba znovu
   připravit nativní hru (Rebuild native game).
2. Zůstaňte u sebe do 45 metrů, venku a mimo misi. Dál od sebe si hra hosta zase vytváří
   vlastní dopravu.
3. V F10 → Relace přečtěte oba řádek **Sdílený svět**. Hostitel má mít
   „posílám X lidí, Y aut“, host „zobrazeno X z Y, vlastní doprava běží“. Vlastní lidé a auta hosta zatím zůstávají navíc, to je v této verzi schválně.
   Cokoli jiného si opište: říká, co chybí.
4. Každý ujede asi 1 km v autě, které si sám vybere. Druhý sleduje, jestli
   auto jede plynule, jestli v něm řidič sedí a jestli z něj vystoupí.
5. Hru nepřepínejte na pozadí. Na Macu může spojení vydržet i pauzu a filmovou scénu (bez nové herní polohy a důkazu sedadla);
   na Windows to u pauzy není ověřené. Když se hra odpojí, po návratu se připojí sama.
6. Pošlete logy z obou her. Každých 15 s je v nich řádek `LLMP shared world`.
   U připojeného hráče (guest, nikoli hostitele) je navíc po 5 s souvislého měření
   `LLMP mirror rehearsal`: procento označuje jen snímky s vyhodnocenou kontrolou,
   ne všechny snímky hry ani skutečně viditelné vykreslení. Nezměřené snímky,
   ztráta spojení či změna autority přeruší okno; další řádek uvádí počet
   zahozených neúplných oken a dobu bez souvislého důkazu. Délka mezery běží od
   posledního úspěšného ověření do následujícího, i přes hranici pětisekundového
   výpisu. Jde o diagnostiku připravenosti na skrytí vlastních lidí a aut, nikoli
   o potvrzení stejného herního světa na obou obrazovkách.

## Nejkratší společný test

1. Jeden tester otevře `Hostovat LAN`, zvolí dostupný soukromý adaptér a
   spustí místní server. Chvíli počká na ověřenou pozvánku.
2. Druhý vybere skutečný nalezený server nebo zadá přesnou privátní adresu.
   Kliknutí na JOIN musí opravdu spustit hru a připojit oba hráče. Nezveřejňuj
   UDP porty 27890/27891 do internetu.
3. V původním světě ověřte, že se vidíte navzájem, můžete chodit, běhat,
   nastoupit do vozidla, vyměnit sedadla, vystoupit a opět se připojit.
4. F10: nastav jedno oprávnění hosta, ověř jeho skutečný efekt a zase ho odeber.
   Během mise/závodu musí být příslušné možnosti pozastavené. F3: ověř
   skutečný průběh dostupné aktivity, nejen popisek.
5. F4: nový vzhled, šipky, Enter, Backspace. Myš zatím není aktivní; její
   bezpečné propojení se skutečným GTA vstupem se ještě testuje.
6. Ukončete hru i relay, znovu se připojte a zopakujte s opačným hostitelem.
   Kontrolujte, že původní běžné savy nezměnil žádný testovací host.

Community je jiný režim: oddělený účet/profil, žádný story save, žádné herní
admin pravomoci ani trainer. Aktuálně je veřejný vstup uzavřený, i když účty,
virtuální vlastnictví a autentizovaný přenos mají laboratorní ověření.

## Výsledek stačí poslat stručně

- Přesný zdroj z QA balíčku a verze hry na obou systémech.
- Windows host: kroky 1–6 ano/ne a první problém.
- Mac host: kroky 1–6 ano/ne a první problém.
- Skutečné mise a Community: co přesně proběhlo, nebo „netestováno“.

Neposílej soukromé cesty, přístupové údaje, IP, GTA soubory ani obsah savu.
Další požadavky jsou v [úplném checklistu](FINAL-ACCEPTANCE-CHECKLIST.md).
