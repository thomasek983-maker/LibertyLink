# LibertyLink — chaos proxy (síťová odolnost)

Samostatný Go testovací nástroj `chaos.go` (+ `chaos_test.go`) pro
deterministickou simulaci **zpoždění, ztráty, duplicity a změny pořadí
UDP paketů** mezi dvěma lokálními testovacími klienty a relayem.

Nástroj **nemění herní protokol**: payloady jsou neprůhledné bajty, které
se jen kopírují, zpožďují, zahazují, duplikují nebo přehazují. Obsah
paketů se nikdy neprohlíží, neloguje ani neukládá — statistiky jsou jen
čítače.

`go.mod` je tu jen pro samostatné spuštění testů mimo repozitář; při
začlenění do integračních testů se nekopíruje (balíček `chaos` se buď
importuje, nebo se soubory přesunou jako podbalíček).

## Dvě vrstvy

### 1. `Engine` — čisté jádro s fake-clock

Rozhoduje o osudu každého paketu: doručit hned / později, zahodit,
duplikovat, přehodit pořadí. Čas dodává volající, takže jednotkové
testy běží na falešných hodinách bez socketů a bez čekání.

```go
e, err := chaos.NewEngine(chaos.Config{
    Seed:                 42,          // reprodukovatelný scénář
    LossProbability:      0.05,        // 5 % paketů se ztratí
    DuplicateProbability: 0.02,        // 2 % dostanou kopii navíc
    MinDelay:             20 * time.Millisecond,
    MaxDelay:             120 * time.Millisecond,
    Jitter:               30 * time.Millisecond,
    ReorderWindow:        4,           // okno pro přehazování pořadí
    MaxQueue:             1024,        // omezená fronta
})

_ = e.Submit(flow, payload, now)       // flow = nezávislý proud
for _, d := range e.Poll(now) {        // doručené kopie
    // d.Flow, d.Seq, d.Payload (kopie, bajtově totožná)
}
st := e.Stats()                        // jen čítače
```

Vlastnosti jádra:

- **Determinismus:** PRNG (splitmix64) je implementovaný v balíčku, ne
  z `math/rand`, takže stejný seed + stejná posloupnost volání dá vždy
  stejné osudy paketů, na libovolném stroji i verzi Go. Seed patří do
  záznamu každého selhaného testu.
- **Pořadí losování je pevné:** ztráta → duplicita → zpoždění kopií →
  shuffle reorder okna. Zahozený paket další losování nespotřebuje.
- **Zpoždění** kopie je rovnoměrné v `[MinDelay, MaxDelay] + [0, Jitter]`.
- **Reorder:** při `ReorderWindow > 1` se pakety per flow drží, dokud se
  okno nenaplní, neuplyne `ReorderHold` (výchozí 50 ms) od nejstaršího,
  nebo test nezavolá `FlushReorder`. Pak se okno seedovaně zamíchá a
  zpoždění se počítá od uvolnění.
- **Omezená fronta:** `MaxQueue` (výchozí 1024) kryje reorder buffery i
  naplánovaná doručení včetně duplicit. Přetečení se zahazuje a počítá
  (`QueueFullDropped`), paket se nikdy neduplikuje jen napůl.
  `MaxPacketBytes` (výchozí 16 KiB) stejně zahazuje příliš velké
  payloady.
- **Statistiky** (`Stats`): odeslané, přijaté, ztracené, duplicitní
  kopie, doručené, doručené mimo pořadí, zahozené kvůli frontě /
  velikosti, aktuální obsazení front. Žádný obsah paketů.
- Engine je bezpečný pro souběžné volání, ale přesný replay vyžaduje
  synchronizovanou posloupnost volání (jako u skutečné sítě záleží na
  pořadí příchodu).

### 2. `Proxy` — tenká UDP vrstva, jen loopback

Přeposílá mezi explicitně zadanými loopback porty klientů a relaye a
aplikuje engine v obou směrech. Každý klient má vlastní upstream socket
k relayi, takže relay vidí dva různé loopback endpointy stejně jako při
přímém připojení. Flow `2*i` = klient *i* → relay, `2*i+1` = relay →
klient *i*.

```go
proxy, err := chaos.NewProxy(chaos.ProxyConfig{
    Engine:    chaos.Config{Seed: 42, LossProbability: 0.05, /* … */},
    RelayAddr: "127.0.0.1:27890",
    ClientListenAddrs: []string{"127.0.0.1:27891", "127.0.0.1:27892"},
})
err = proxy.Start()   // klienti se připojují na 27891/27892 místo 27890
defer proxy.Close()
```

Bezpečnostní pojistky (ověřuje `ProxyConfig.Validate` i `NewProxy`):

- **Pouze loopback a pouze IP literály.** Veřejné, LAN, unspecified
  (`0.0.0.0`), broadcast ani multicast adresy se odmítnou
  (`ErrNotLoopback`); hostname se odmítne také (`ErrInvalidAddress`),
  aby se nic neresolvovalo. IPv6 loopback `[::1]` je povolený.
- **Explicitní testovací porty.** Port 0 se odmítne, pokud test výslovně
  nenastaví `AllowEphemeralPorts` (pak skutečný port vrátí
  `Proxy.ClientAddr`). Port relaye musí být explicitní vždy.
- **Žádné broadcasty, žádný odposlech, žádná veřejná síť.** Proxy mluví
  jen s nakonfigurovanými loopback adresami a odpověď relayi pošle jen
  na poslední adresu, ze které klient skutečně poslal.
- Nejvýš 2 klienti (`MaxClients`), duplicitní listen adresy se odmítnou.
- Žádné logování; `Proxy.Stats()` vrací jen čítače přeposlání a chyb.

## Bezpečné scénáře

Ve všech scénářích běží relay na `127.0.0.1:27890`, klienti se místo
přímo na něj připojí přes proxy na `127.0.0.1:27891` a `127.0.0.1:27892`.
Každý scénář má seed — selhání se reprodukuje zopakováním se stejným
seedem a stejnou konfigurací.

| Scénář | Konfigurace (nad rámec seedu) | Co se ověřuje |
|---|---|---|
| Reconnect | `LossProbability: 0.2`, `MinDelay: 50ms`, `MaxDelay: 300ms` | Klient se po výpadku znovu zaregistruje, staré pakety po reconnectu neoživí session, TTL registrace (3 s) běží správně. |
| Host change | `LossProbability: 0.1`, `ReorderWindow: 6`, `MaxDelay: 150ms` | Předání hostitele při zpožděných/přeházených zprávách; oprávnění se nepřenese na špatného hráče, duplicitní předání je idempotentní. |
| Zrušení oprávnění traineru | `DuplicateProbability: 0.3`, `MaxDelay: 200ms` | Zpožděný/duplicitní příkaz traineru po zrušení oprávnění se odmítne; serverové oprávnění (LLA1) rozhoduje, ne čas odeslání. |
| Chat / pozvánky | `LossProbability: 0.15`, `DuplicateProbability: 0.2`, `ReorderWindow: 8` | LLC1 dedup a reorder okno chatu, pozvánka se přijme/odmítne právě jednou, expirace pozvánky platí i při zpožděné odpovědi, legacy klient nic nedostane. |
| Mise (story co-op) | `MinDelay: 80ms`, `MaxDelay: 250ms`, `Jitter: 50ms`, `LossProbability: 0.05` | Checkpointy/triggery mise při latenci, fail/retry, izolace savu hostitele, dokončení se potvrdí právě jednou. |
| Minihry (F3, závody, Time Trial) | `LossProbability: 0.1`, `ReorderWindow: 4`, `MaxDelay: 100ms` | Pořadí výsledků určuje server, duplicitní/zpožděné hlášení cíle nezmění výsledek, Time Trial zůstává jen pro hostujícího řidiče. |

Doporučený postup: začít mírným profilem (ztráta 1–5 %, zpoždění do
50 ms), pak přidávat jeden jev po druhém a teprve nakonec kombinace.
Extrémní profily (`LossProbability: 1`, sekundová zpoždění) patří do
jednotkových testů jádra, ne do ručního hraní.

## Propojení s integračními testy

- **Jednotkové/integrační testy bez socketů:** použijte přímo `Engine`
  s fake-clock. Test posílá pakety přes `Submit` v časech, které si sám
  volí, a doručené kopie předává protistraně (relay/klient adaptér).
  Scénář je plně deterministický a rychlý; seed se zapisuje do názvu
  nebo logu testu.
- **Testy se skutečnými klienty:** postavte `Proxy` před relay na
  loopbacku, klienty namiřte na listen porty proxy. Pro automatizované
  testy je tu `AllowEphemeralPorts` + `ClientAddr`, pro ruční scénáře
  explicitní porty 27891/27892.
- Po skončení scénáře porovnejte `Stats()` (kolik se ztratilo /
  duplikovalo / přehodilo) s očekáváním testu — důkaz, že impairment
  skutečně proběhl, ne jen že test prošel na čisté síti.
- Nástroj se připojí ke stávajícím integračním testům jako další
  transportní vrstva; herní protokol ani čísla paketů se nemění.

## Co nástroj záměrně nedělá

- Neposílá nic na veřejnou síť ani na LAN, nebroadcastuje, neodposlouchává
  cizí provoz — jen přeposílá mezi nakonfigurovanými loopback porty.
- Neprohlíží, neloguje ani neukládá obsah paketů; statistiky jsou čítače.
- Nemění payloady ani protokol, nepřiřazuje čísla paketů ani capability
  bity a nezavádí nové herní API.
- Nesimuluje ztrátu celého spojení, fragmentaci, MTU ani chování NATu —
  na to jsou scénáře reconnect/host-change výše jen na úrovni paketů.
- Není to zátěžový nástroj: fronta je omezená a přetečení se zahazuje.

## Testy

```sh
go vet ./...
go test ./...
go test -race ./...
```

`chaos_test.go` pokrývá fake-clock determinismus se seedem (i rozdíl při
jiném seedu), ztrátu, duplicitu, hranice zpoždění, reorder permutaci,
hold/flush okna, limit fronty včetně duplicit, příliš velké pakety,
kopírování payloadu, validaci konfigurace, odmítnutí ne-loopback adres
(včetně broadcastu, multicastů, hostname a portu 0 bez povolení) a
souběžné volání. Skutečný loopback test (echo relay přes proxy i totální
ztráta) se přeskočí, když prostředí UDP loopback nedoručuje — sonduje si
to sám.

## LibertyLink audit hardening (test-only)

Before use, the imported source was audited and hardened. Proxy now pins each test slot to the first loopback source; packets from any second local source are rejected (reconnect with a different UDP source requires a new proxy/test slot by design). Upstream sockets bind explicitly to loopback. Client listener cannot equal the relay address. Proxy queue, packet bytes, held-memory product, delay/jitter/hold, reorder window and poll interval are capped. NaN/Inf probabilities are rejected. A proxy automatically closes after 30 seconds by default (maximum 120 seconds), and cannot start after close. The real-socket safety fixture requires actual loopback echo, rejects a second source, and verifies timed closure. It uses ephemeral isolated test sockets, never existing game endpoints or traffic.

A seed reproduces the pure engine only for the same controlled Submit/Poll call sequence and caller clock. Real socket scheduling can differ and is not claimed to be a deterministic wall-clock replay.
