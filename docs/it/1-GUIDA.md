# Guida al nucleo

Vale per ogni motore: spiega come ragiona OnlineForAll e come si usa dal C++. Per Unreal c'è anche [2-UNREAL.md](2-UNREAL.md), per Unity, Godot e altri linguaggi [3-ALTRI_MOTORI.md](3-ALTRI_MOTORI.md). Prima di pubblicare un gioco leggi [4-SICUREZZA_E_LIMITI.md](4-SICUREZZA_E_LIMITI.md).

I pezzi di codice di questa pagina vengono compilati da `tools\check_docs.ps1`: se smettono di funzionare, il controllo fallisce.

1. [Le idee](#1-le-idee)
2. [I primi dieci minuti](#2-i-primi-dieci-minuti)
3. [Chi è il giocatore](#3-chi-è-il-giocatore)
4. [Aprire, cercare, entrare](#4-aprire-cercare-entrare)
5. [Dentro la lobby](#5-dentro-la-lobby)
6. [La partita](#6-la-partita)
7. [La chat](#7-la-chat)
8. [La chat di prossimità](#8-la-chat-di-prossimità)
9. [La voce](#9-la-voce)
10. [I messaggi del gioco](#10-i-messaggi-del-gioco)
11. [Connessioni che cadono](#11-connessioni-che-cadono)
12. [Gli amici: il gruppo](#12-gli-amici-il-gruppo)
13. [Strumenti per la partita](#13-strumenti-per-la-partita)
14. [Provare con una rete cattiva](#14-provare-con-una-rete-cattiva)
15. [Cambiare o sostituire i pezzi](#15-cambiare-o-sostituire-i-pezzi)
16. [Tutti gli eventi](#16-tutti-gli-eventi)
17. [Tutti gli errori](#17-tutti-gli-errori)
18. [Limiti e misure](#18-limiti-e-misure)
19. [Quando qualcosa non va](#19-quando-qualcosa-non-va)

## 1. Le idee

**Una persona ospita, le altre si collegano a lei.** Chi ospita (*host*) è un giocatore oppure un programma senza schermo. Non serve nessun server a pagamento.

**L'host decide, gli altri chiedono.** Un giocatore non "cambia squadra": chiede di cambiarla. L'host controlla e, se va bene, lo dice a tutti. Se dice di no arriva l'evento `Refused`.

**Si guarda lo stato, si ascoltano gli eventi.** `GetLobby()` e `GetMembers()` dicono sempre com'è la situazione. Gli eventi dicono che cosa è appena cambiato. Per disegnare la schermata della lobby basta lo stato.

**Un solo filo.** Ogni fotogramma si chiama `Update` e poi `PollEvent` finché risponde falso. Nessuna funzione aspetta la rete (eccetto `ResolveAddress`) e nessuna richiamata arriva da un altro thread.

**Le funzioni rispondono subito con un `Error`.** `None` vuol dire "richiesta partita", non "accettata": l'esito vero arriva come evento.

| Pezzo | File | A che cosa serve |
|---|---|---|
| `Session` | `session.h` | lobby, squadre, chat, voce, messaggi, riconnessione |
| `LanDirectory`, `QuickMatch` | `directory.h` | cercare lobby, il pulsante "Gioca" |
| `Party` | `party.h` | amici che restano insieme da una lobby all'altra |
| `ChatRules`, `WordFilter` | `chat.h` | chi sente chi, e quanto forte |
| `LagCompensator`, `ActionGuard`, `InterestGrid`, `DeltaList` | `gameplay.h` | strumenti per la partita |
| `BalanceTeams` | `teams.h` | squadre pari |
| `NetHost` | `net_host.h` | solo le connessioni, per chi vuole costruire altro |
| `SimNetwork` | `sim_network.h` | una rete finta e cattiva, per provare |

Ogni pezzo si può usare da solo.

## 2. I primi dieci minuti

Per aggiungere il nucleo a un progetto C++17: metti `core/include` tra le cartelle degli header e compila i file di `core/src`. Non ci sono altre dipendenze (su Windows vengono collegate da sole `ws2_32` e `bcrypt`). Con CMake: `add_subdirectory(OnlineForAll)` e `target_link_libraries(gioco ofa)`.

Questo è un programma completo. Avvialo due volte: il primo apre la lobby, il secondo la trova.

```cpp
#include "ofa/ofa.h"
#include <cstdio>
#include <thread>

int main()
{
	ofa::SessionConfig config;
	config.net.gameId = "il-mio-gioco";      // giochi diversi non si vedono tra loro

	ofa::Session session(ofa::OpenUdpSocket(ofa::DefaultPort, ofa::DefaultPortCount), config);
	ofa::LanDirectory directory(ofa::OpenUdpSocket(0), config.net.gameId);
	ofa::QuickMatch quick(session, directory);

	ofa::QuickMatchRequest play;
	play.me.id = ofa::MakePlayerId(ofa::MakePlayerSecret());
	play.me.name = "Anna";
	play.create.name = "La lobby di Anna";
	quick.Start(play);                       // trova una lobby, o la apre

	for (;;)                                 // il ciclo del gioco
	{
		const uint64_t now = ofa::SteadyNowMs();
		session.Update(now);
		quick.Update(now);

		ofa::Event e;
		while (session.PollEvent(e))
		{
			if (e.type == ofa::EventType::Joined) { session.SendChat(ofa::channels::All, "Ciao!"); }
			if (e.type == ofa::EventType::Chat) { std::printf("%s: %s\n", e.chat.fromName.c_str(), e.chat.text.c_str()); }
		}
		std::this_thread::sleep_for(std::chrono::milliseconds(16));
	}
}
```

`OpenUdpSocket` risponde vuoto se le porte sono tutte occupate: in un gioco vero controllalo prima di creare la `Session`. Un esempio più lungo, con la tastiera, è in `examples/console/main.cpp`.

Nei prossimi pezzi `session` è questa sessione.

## 3. Chi è il giocatore

Ogni persona ha un numero, sempre lo stesso. Nasce da un segreto di 16 byte che il gioco crea la prima volta e conserva in un file sul computer del giocatore.

```cpp
ofa::Bytes secret = LoadFile("player.key");  // la tua funzione
if (secret.size() != 16)
{
	secret = ofa::MakePlayerSecret();
	SaveFile("player.key", secret);
}
ofa::LocalPlayer me;
me.id = ofa::MakePlayerId(secret);
me.name = "Anna";
me.attributes["livello"] = "12";             // quello che vuoi che gli altri vedano
```

Il numero serve a riconoscere le persone (silenziare, espellere), non a dimostrare chi sono: un giocatore disonesto può dichiarare quello di un altro. Se il gioco esce su Steam o Epic, metti in `me.ticket` la prova che dà la piattaforma e controllala dall'host:

```cpp
config.verifyIdentity = [](const ofa::LocalPlayer& who, const ofa::Address&)
{
	return PlatformTicketIsGood(who.id, who.ticket);  // la tua funzione
};
```

La risposta deve essere immediata. Se la piattaforma risponde più tardi, accetta e poi usa `Kick`.

I nomi doppi vengono corretti da soli (`Anna`, `Anna (2)`).

## 4. Aprire, cercare, entrare

### Aprire

```cpp
ofa::LobbySettings lobby;
lobby.name = "Venerdì sera";
lobby.mode = "assalto";
lobby.map = "rifugio";
lobby.maxPlayers = 10;                       // da 2 a 64, host e bot compresi
lobby.teams = 2;                             // 0: senza squadre
lobby.visibility = ofa::Visibility::Private; // si trova solo con il codice
lobby.password = "gatto";                    // "" = nessuna
lobby.requireReady = true;                   // si parte solo se tutti sono pronti
lobby.attributes["lingua"] = "it";
if (session.Host(lobby, me) == ofa::Error::None)
{
	ShowCode(session.GetLobby().code);       // sei caratteri, facili da leggere a voce
}
```

### Cercare

```cpp
directory.Search();           // le lobby pubbliche
directory.Search("K7M2QP");   // quella con questo codice, anche se è privata
```

I risultati crescono in un secondo o due. Ogni fotogramma chiama `directory.Update(now)` (oppure `quick.Update(now)`, che lo fa già) e leggi:

```cpp
directory.Update(now);
for (const ofa::LobbyListing& l : directory.GetResults())
{
	DrawRow(l.name, l.players, l.maxPlayers, l.pingMs, l.hasPassword, l.IsJoinable());
}
```

`LanDirectory` cerca nella **rete locale**. Per una ricerca su internet serve un elenco che stia su internet: vedi [15](#15-cambiare-o-sostituire-i-pezzi).

### Entrare

```cpp
session.Join(directory.GetResults()[0].address, me, "gatto");

ofa::Address typed;                          // oppure un indirizzo scritto a mano
if (ofa::ParseAddress("192.168.1.20", ofa::DefaultPort, typed)) { session.Join(typed, me); }
```

La risposta è `Joined` o `JoinFailed` con il motivo. La password non viaggia mai: il giocatore dimostra di conoscerla.

Attraverso internet funziona solo se chi ospita ha aperto la porta UDP (47700) sul suo router, oppure con una rete come Steam o EOS al posto del socket.

### Il pulsante "Gioca"

```cpp
ofa::QuickMatchRequest play;
play.me = me;
play.create = lobby;                         // come sarà la lobby, se non se ne trova una
play.required["lingua"] = "it";              // deve essere uguale
play.preferred["esperienza"] = "alta";       // meglio se uguale, per i primi 3 secondi
quick.Start(play);
```

`mode` e `map` di `create` dicono anche che cosa si cerca (vuoto: va bene tutto). Se una lobby rifiuta, `QuickMatch` prova la successiva; dopo 6 secondi ne apre una. `quick.GetState()` dice a che punto è, `quick.Cancel()` rinuncia.

## 5. Dentro la lobby

```cpp
for (const ofa::Member& m : session.GetMembers())
{
	DrawPlayer(m.name, m.team, m.ready, m.host, m.bot, m.connected, m.pingMs);
}
session.SetReady(true);
session.SetTeam(1);
session.SetAttribute("operatore", "Bora");   // "" lo toglie
```

Solo per l'host:

```cpp
session.MovePlayer(player, 0);
session.Balance("livello");                  // squadre pari per numero e per il numero in "livello"
session.Kick(player);
session.Ban(player);                         // non rientra finché esiste questa lobby
ofa::PlayerId bot = 0;
session.AddBot("Bot Rino", 1, &bot);
session.RemoveBot(bot);
lobby.map = "porto";
session.ChangeSettings(lobby);
```

Gli altri possono votare: `session.VoteKick(player)`. L'espulsione passa con più della metà dei voti degli altri; l'host non si può votare.

I bot sono posti occupati: a farli giocare pensa il gioco.

## 6. La partita

OnlineForAll tiene insieme le persone; **la partita vera la fa il motore**, con la sua replica, o il gioco con i [messaggi](#10-i-messaggi-del-gioco). L'host dice "si parte" e dà a tutti le istruzioni per arrivarci, fino a 1024 byte a tua scelta:

```cpp
session.StartMatch("porto;seme=42;7777");    // host
```

Tutti ricevono `MatchStarted` con quel testo; chi entra a partita iniziata lo trova in `GetLobby().matchData`. Alla fine `session.EndMatch()`: si torna in lobby ancora insieme e tutti di nuovo "non pronti".

Durante la partita la lobby resta viva: chat, voce, espulsioni e riconnessioni continuano. Per questo `Update` va chiamato anche mentre si carica una mappa. Se il caricamento blocca il gioco, alza `config.net.timeoutMs` oltre il tempo di caricamento più lungo.

Per i momenti da sincronizzare usa l'orologio comune: `session.GetHostTime()` è uguale per tutti, a meno di pochi millisecondi.

## 7. La chat

```cpp
session.SendChat(ofa::channels::All, "Buona partita");
session.SendChat(ofa::channels::Team, "Andiamo a sinistra");
session.SendChat(ofa::channels::Private, "Ti aspetto dopo", player);
session.SendChatLine("/t andiamo a sinistra", ofa::channels::All);  // quello che ha scritto il giocatore
```

| Canale | Si sceglie scrivendo | Chi lo riceve |
|---|---|---|
| `All` | `/a` | tutti |
| `Team` | `/t` | la squadra |
| `Group` | `/g` | gli amici con lo stesso `group` |
| `Nearby` | `/n` | chi è abbastanza vicino |
| `Private` | `/w Nome` | una persona |

I messaggi arrivano come evento `Chat`, anche a chi li ha scritti. Il testo è già pulito: niente caratteri di controllo né segni che rovesciano la scrittura. Mostralo come testo semplice, non dentro un formato che interpreta codici.

**Chi non deve ricevere un messaggio non lo riceve davvero.** Decide l'host: un programma truccato non può leggere la chat della squadra avversaria (se non è quello dell'host).

### Frasi pronte

Costano pochi byte e ognuno le legge nella sua lingua:

```cpp
session.SendQuick(ofa::channels::Team, PhraseEnemyAt, RoomKitchen);
// chi riceve: e.chat.kind == MessageKind::Quick, e.chat.quickId, e.chat.quickValue
```

### Regole, filtri, comandi

```cpp
config.chat.lifeRule = ofa::LifeRule::Separated; // chi è eliminato parla solo con chi è eliminato
config.maxChatCharacters = 200;
config.chatPerSecond = 1;                        // in media
config.chatBurst = 5;                            // quanti di seguito

ofa::WordFilter filter;
filter.Add("parolaccia");
config.textFilter = [filter](ofa::PlayerId, std::string& text) { text = filter.Apply(text); return true; };
```

```cpp
session.OnCommand = [&](const std::string& name, const std::string&)
{
	if (name == "pronto") { session.SetReady(true); return true; }
	return false;                                // sconosciuto
};
```

Tra un round e l'altro si può lasciar parlare tutti con tutti: `session.GetChatRules().open = true` (sull'host).

### Un canale tuo

```cpp
ofa::ChatChannel radio;
radio.id = 10;
radio.name = "Radio";
radio.alias = "r";
radio.scope = ofa::ChatScope::Everyone;
config.chat.channels.push_back(radio);
config.chat.custom = [](const ofa::ChatPerson& from, const ofa::ChatPerson& to, const ofa::ChatChannel& channel, bool, double volume)
{
	if (channel.id != 10) { return volume; }
	return HasRadio(from.id) && HasRadio(to.id) ? 1.0 : 0.0;   // l'ultima parola è del gioco
};
```

I canali vanno configurati uguali su tutti i computer.

### Silenziare e segnalare

```cpp
session.Mute(player, true, true);                // scritto, voce: solo per me
session.Report(player, "insulti");               // l'host riceve Reported con gli ultimi messaggi
```

## 8. La chat di prossimità

Serve che l'host sappia dove sono i giocatori. Una decina di volte al secondo:

```cpp
for (const ofa::Member& m : session.GetMembers())
{
	ofa::Presence p;
	p.position = MouthOf(m.id);                  // la tua funzione, nell'unità del tuo gioco
	p.placed = true;
	p.alive = IsInPlay(m.id);
	session.SetPresence(m.id, p);
}
```

Dopo, scritto e voce sul canale `Nearby` arrivano solo a chi è vicino, con il volume giusto in `e.volume`.

```cpp
session.SendChat(ofa::channels::Nearby, "Zitti, è qui", 0, ofa::Loudness::Whisper);

config.chat.proximity.whisper = { 100, 400 };    // pieno fino a 100, muto da 400
config.chat.proximity.normal = { 300, 1500 };    // i valori predefiniti sono centimetri: con i metri cambiali
config.chat.proximity.shout = { 800, 4000 };
config.chat.proximity.falloff = 1.5;             // più alto: si spegne prima
config.chat.proximity.hearOpponents = true;      // gli avversari sentono
config.chat.occlusion = [](const ofa::Vec3& mouth, const ofa::Vec3& ear)
{
	return WallBetween(mouth, ear) ? 0.35 : 1.0; // i muri smorzano
};
```

Un giocatore può ascoltare da un'altra parte (una telecamera, un drone):

```cpp
p.ear = DronePosition(player);
p.earElsewhere = true;
```

`occlusion` viene chiamata solo per chi è a portata e la voce ricorda la risposta per 100 ms, quindi può fare un controllo di collisione.

## 9. La voce

Il nucleo **trasporta** la voce e decide chi la sente. Microfono, compressione e altoparlante sono del motore. In Unreal sono già collegati; altrove servono una libreria come Opus e l'audio del motore.

```cpp
session.SendVoice(ofa::channels::Team, opusPacket);   // un pacchetto ogni 20-100 ms, al massimo 900 byte
```

Chi riceve ha l'evento `Voice`: `e.player`, `e.data` com'era stato mandato, `e.volume`. I pacchetti possono perdersi o arrivare in disordine: tieni un piccolo ritardo (60-100 ms) prima di suonarli.

La banda è dell'host: con 32 kbit/s a testa, una persona che parla a nove costa all'host circa 300 kbit/s in uscita.

## 10. I messaggi del gioco

Per tutto quello che il motore non replica: scelta degli operatori, voto della mappa, o un gioco intero, se è semplice.

```cpp
ofa::ByteWriter w;
w.U8(3).U32(42).Str("porta nord").F32(0.5f);
session.SendToHost(1, w.Data);                                       // dal giocatore
session.SendTo(player, 1, w.Data);                                   // dall'host a uno
session.SendToAll(2, w.Data, ofa::Delivery::Unreliable);             // a tutti, veloce ma senza garanzia
```

Chi riceve legge con le stesse chiamate, nello stesso ordine:

```cpp
if (e.type == ofa::EventType::GameMessage && e.channel == 1)
{
	ofa::ByteReader r(e.data);
	const int kind = r.U8();
	const uint32_t item = r.U32();
	const std::string place = r.Str(64);         // al massimo 64 byte
	const float when = r.F32();
	if (r.Done()) { Use(e.player, kind, item, place, when); }
}
```

`Done()` è vero solo se tutto è stato letto e non avanza niente: controllalo **sempre**, perché i dati possono venire da un programma truccato. E ricorda che vuol dire solo "ben scritto", non "permesso".

- `Reliable`: arriva di sicuro e in ordine, fino a 64 KB. Per ciò che conta.
- `Unreliable`: può perdersi; fino a circa 1000 byte. Per ciò che viene rimandato di continuo, come le posizioni.

## 11. Connessioni che cadono

Non serve fare niente. Se la rete cade, chi gioca riceve `Reconnecting` e riprova da solo; il suo posto resta occupato per `keepPlaceMs` (60 secondi). Al ritorno riceve `Reconnected`, con squadra e attributi di prima. Gli altri intanto vedono `connected == false`.

Rientra solo il computer che era uscito: ha un gettone segreto, il nome non basta.

```cpp
config.keepPlaceMs = 120000;
config.net.timeoutMs = 10000;                    // silenzio dopo cui la connessione è persa
config.hostMigration = true;                     // se l'host se ne va, la lobby passa a un altro
```

Con `hostMigration` la **lobby** continua con chi c'è da più tempo (evento `HostChanged`). La partita in corso no: il suo stato era sul computer che è andato via. In più tutti conoscono l'indirizzo di rete di tutti: tra sconosciuti lasciala spenta.

## 12. Gli amici: il gruppo

`Party` è una piccola sessione privata a parte, che resta mentre si passa da una lobby all'altra.

```cpp
ofa::Party party(ofa::OpenUdpSocket(ofa::DefaultPort, ofa::DefaultPortCount), config);
party.Create(me);                                // chi guida; gli amici entrano con party.Join
// ...chi guida entra in una lobby, poi:
party.Bring(session.GetHostAddress());
```

```cpp
party.Update(now);                               // tutti, ogni fotogramma
ofa::Party::Invitation go;
if (party.TakeInvitation(go))
{
	me.group = party.GetGroup();                 // stessa squadra, e canale Group
	session.Join(go.lobby, me, go.password);
}
```

Se chi guida **ospita** la lobby, passa un indirizzo di questo computer con la porta della sessione: gli amici useranno l'indirizzo a cui già lo vedono.

```cpp
ofa::Address here;
ofa::ParseAddress("127.0.0.1", session.GetPort(), here);
party.Bring(here);
```

## 13. Strumenti per la partita

Funzionano anche senza `Session`, con qualunque rete.

### Compensazione del ritardo

Chi spara vede gli altri dov'erano qualche decina di millisecondi fa. Il server ricorda le posizioni e controlla il colpo in quel momento.

```cpp
ofa::LagCompensator lag(250);                    // indietro di 250 ms al massimo
// 30-60 volte al secondo:
lag.Record(player, now, { { ofa::HitShapeKind::Sphere, HeadOf(player), {}, { 12, 0, 0 }, TagHead },
                          { ofa::HitShapeKind::Capsule, ChestOf(player), {}, { 30, 0, 60 }, TagBody } });
// quando arriva un colpo:
for (const ofa::RewindHit& hit : lag.Raycast(shotTime, now, origin, direction, 10000, shooter))
{
	Damage(hit.entity, hit.tag == TagHead ? 100 : 30);
	break;                                       // il primo è il più vicino
}
```

I muri non li conosce: controllali tu, adesso, prima di dare il danno. Dopo un teletrasporto `lag.Reset(player)`. Con 10 giocatori di 16 forme un colpo costa circa 10 microsecondi.

### Richieste impossibili

```cpp
ofa::ActionGuard guard;
ofa::ActionRule rifle;
rifle.intervalMs = 60000.0 / 700;                // 700 colpi al minuto
rifle.maxDistance = 200;                         // da dove il server crede che sia
guard.SetRule(ActionShoot, rifle);

switch (guard.Check(player, ActionShoot, now, Distance(origin, HeadOf(player))))
{
case ofa::Verdict::Allow: Shoot(player); break;
case ofa::Verdict::Deny: break;                  // capita, su una rete cattiva
case ofa::Verdict::Disconnect: session.Kick(player); break;
}
```

### Che cosa vale la pena mandare

```cpp
ofa::InterestGrid grid(2000);
grid.Set(player, HeadOf(player));
std::vector<uint64_t> near8 = grid.Query(origin, 8000);
```

### Liste che restano uguali

Buchi nei muri, porte, oggetti a terra: si mandano solo i cambiamenti, e chi arriva tardi riceve tutto.

```cpp
ofa::DeltaList doors;                            // server
doors.Set(12, { 1 });
session.SendTo(player, 5, doors.MakeDelta(0));   // 0: tutto; altrimenti l'ultima revisione mandata

ofa::DeltaList mine;                             // gli altri
std::vector<uint32_t> changed;
if (mine.ApplyDelta(e.data, &changed)) { for (uint32_t id : changed) { RedrawDoor(id); } }
```

### Squadre pari

```cpp
std::map<ofa::PlayerId, int> teams = ofa::BalanceTeams({ { 1, 0, 50 }, { 2, 7, 30 }, { 3, 7, 40 }, { 4, 0, 10 } }, 2);
```

## 14. Provare con una rete cattiva

`SimNetwork` è una rete finta in memoria: più computer in un programma solo, con ritardi, perdite e interruzioni a comando. Con lo stesso seme succede sempre la stessa cosa, quindi un errore si può rivedere.

```cpp
ofa::SimNetwork network(42);
network.Conditions.latencyMs = 80;
network.Conditions.jitterMs = 40;
network.Conditions.loss = 0.1;
ofa::Session a(network.Open(1, ofa::DefaultPort), config);   // computer 1
ofa::Session b(network.Open(2, ofa::DefaultPort), config);   // computer 2
a.Host(lobby, me);
for (int i = 0; i < 1000; ++i)
{
	network.Advance(10);
	a.Update(network.GetNow());
	b.Update(network.GetNow());
	if (i == 500) { network.SetOffline(2, true); }           // stacca il cavo
}
```

## 15. Cambiare o sostituire i pezzi

| Voglio | Tocco |
|---|---|
| giocare su internet senza aprire porte | un `IDatagramSocket` sopra Steam Networking o EOS P2P |
| cercare lobby su internet | una `IDirectory` sopra EOS, Steam o un tuo sito |
| identità sicure | `SessionConfig::verifyIdentity` |
| cifrare il traffico | un `IDatagramSocket` che cifra e poi usa quello vero |
| regole di chat diverse | `ChatRules::custom`, `channels`, `occlusion` |
| un altro filtro delle parole | `SessionConfig::textFilter` |

Un socket sono quattro funzioni:

```cpp
class MySocket : public ofa::IDatagramSocket
{
public:
	bool Send(const ofa::Address&, const uint8_t*, size_t) override { return true; }        // può perdersi
	bool Receive(ofa::Address&, ofa::Bytes&) override { return false; }                     // mai bloccare
	bool Broadcast(uint16_t, uint16_t, const uint8_t*, size_t) override { return false; }   // se non esiste
	uint16_t GetPort() const override { return 0; }
};
```

`Address` sono due numeri a 64 bit: mettici l'identificativo della piattaforma. Un pacchetto è al massimo di 1200 byte. Tutto il resto (affidabilità, ordine, riconnessione, chat) continua a funzionare senza cambiare niente.

Questi adattatori **non sono inclusi**.

## 16. Tutti gli eventi

| Evento | Quando | Campi |
|---|---|---|
| `Joined` | siamo dentro, i membri sono noti | |
| `JoinFailed` | non siamo entrati | `error` |
| `Left` | siamo fuori | `error` (`None`: l'abbiamo scelto noi) |
| `Reconnecting`, `Reconnected` | la connessione è caduta, è tornata | |
| `HostChanged` | nuovo host | `player` |
| `LobbyChanged` | nome, mappa, regole, fase | |
| `PlayerJoined`, `PlayerLeft`, `PlayerChanged` | persone | `player` |
| `MatchStarted` | si parte | `text` = `matchData` |
| `MatchEnded` | si torna in lobby | |
| `Chat` | un messaggio | `chat` |
| `Voice` | un pacchetto di voce | `player`, `channel`, `volume`, `data` |
| `GameMessage` | un messaggio del gioco | `player`, `channel`, `data` |
| `Refused` | l'host ha detto no | `error` |
| `Reported` (host) | una segnalazione | `player` segnalato, `other` da chi, `text` |
| `Suspicious` (host) | un giocatore manda dati che nessun gioco onesto manda | `player` |

## 17. Tutti gli errori

`ToString(error)` dà il nome, comodo come chiave per le traduzioni.

| Errore | Che cosa vuol dire | Che cosa fare |
|---|---|---|
| `InvalidArgument` | un valore fuori dai limiti | controlla la chiamata |
| `InvalidState` | non ora: per esempio non sei in una lobby | controlla `GetState()` |
| `NotHost` | è una cosa da host | nascondi il pulsante agli altri |
| `NetworkUnavailable` | la rete non risponde o la porta è occupata | |
| `Timeout` | nessuna risposta | indirizzo sbagliato o firewall |
| `VersionMismatch` | versioni diverse del gioco | aggiornare |
| `LobbyFull` | non c'è posto, nella lobby o nella squadra | |
| `WrongPassword`, `Banned`, `Kicked` | lo dice il nome | |
| `AlreadyInLobby` | c'è già qualcuno con questo numero | due copie con lo stesso segreto |
| `NotFound` | giocatore o lobby che non esiste | |
| `MatchInProgress` | la partita è iniziata | |
| `RateLimited` | troppi messaggi in poco tempo | |
| `Rejected` | l'ha rifiutato una regola del gioco | |
| `HostLeft` | l'host ha chiuso | |
| `Flood`, `Protocol` | dati eccessivi o rovinati | |
| `NotAllowed` | le regole della lobby non lo permettono | |
| `SendFailed` | non è partito | |
| `Cancelled` | rinuncia | |
| `AuthFailed` | `verifyIdentity` ha detto no | |
| `NotReady` | qualcuno non è pronto | |
| `ConnectionLost` | caduta, e il ritorno non è riuscito | |

## 18. Limiti e misure

| | |
|---|---|
| giocatori in una lobby | 64 |
| nome del giocatore, della lobby | 32 e 48 caratteri |
| attributi | 16 per giocatore e per lobby; chiave 32 byte, valore 128 |
| `mode`, `map` | 64 e 128 byte |
| `matchData` | 1024 byte |
| messaggio garantito | 64 KB (`maxMessageBytes`) |
| messaggio veloce | circa 1000 byte |
| pacchetto di voce | 900 byte |
| porte | 47700-47707 UDP |

I numeri di versione dei protocolli diversi si rifiutano da soli. Quando cambi i tuoi messaggi, alza `config.net.gameVersion`.

## 19. Quando qualcosa non va

**La lobby non si trova.** Stesso `gameId` e stessa rete? Il Wi-Fi degli ospiti e molte reti di scuole e uffici isolano i computer. Windows chiede il permesso al primo avvio: se è stato negato, va dato dalle impostazioni del firewall. Prova con l'indirizzo scritto a mano: se così funziona, è la ricerca a essere bloccata.

**Da internet non entra nessuno.** Senza porta aperta sul router è normale. Alcuni operatori non danno un indirizzo pubblico: lì serve una rete come Steam o EOS.

**Si cade mentre carica la mappa.** `Update` non viene chiamato: alza `timeoutMs`.

**`AlreadyInLobby` provando due copie sullo stesso computer.** Leggono lo stesso segreto: danne uno diverso alla seconda.

**Nessuno sente la chat di prossimità.** `SetPresence` va chiamato **sull'host**, con `placed = true`, e le distanze devono essere nell'unità del gioco.

**`Host` risponde `InvalidArgument`.** Da 2 a 64 giocatori, nome non vuoto, `me.id` diverso da 0.

**Collegando il codice in un motore i simboli mancano.** `OFA_API` va definito come la macro di esportazione del modulo; se quella macro sta in un header, indicalo con `OFA_CONFIG_HEADER`.
