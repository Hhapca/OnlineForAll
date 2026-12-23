# Guide to the core

It holds for every engine: how OnlineForAll thinks, and how it is used from C++. For Unreal there is also [2-UNREAL.md](2-UNREAL.md); for Unity, Godot and other languages [3-OTHER_ENGINES.md](3-OTHER_ENGINES.md). Before releasing a game read [4-SECURITY_AND_LIMITS.md](4-SECURITY_AND_LIMITS.md).

The pieces of code on this page are compiled by `tools\check_docs.ps1`: if they stop working, the check fails.

1. [The ideas](#1-the-ideas)
2. [The first ten minutes](#2-the-first-ten-minutes)
3. [Who the player is](#3-who-the-player-is)
4. [Open, search, enter](#4-open-search-enter)
5. [Inside the lobby](#5-inside-the-lobby)
6. [The match](#6-the-match)
7. [Chat](#7-chat)
8. [Nearby chat](#8-nearby-chat)
9. [Voice](#9-voice)
10. [Messages of the game](#10-messages-of-the-game)
11. [Connections that fall](#11-connections-that-fall)
12. [Friends: the party](#12-friends-the-party)
13. [Tools for the match](#13-tools-for-the-match)
14. [Trying a bad network](#14-trying-a-bad-network)
15. [Changing or replacing the pieces](#15-changing-or-replacing-the-pieces)
16. [All the events](#16-all-the-events)
17. [All the errors](#17-all-the-errors)
18. [Limits](#18-limits)
19. [When something is wrong](#19-when-something-is-wrong)

## 1. The ideas

**One person hosts, the others connect to them.** The host is a player, or a program without a screen. No paid server is needed.

**The host decides, the others ask.** A player does not "change team": they ask to. The host checks and, if it is fine, tells everybody. A no arrives as the `Refused` event.

**Look at the state, listen to the events.** `GetLobby()` and `GetMembers()` always say how things are. Events say what has just changed. The state alone is enough to draw a lobby screen.

**One thread.** Every frame call `Update`, then `PollEvent` until it returns false. No function waits for the network (except `ResolveAddress`) and no callback comes from another thread.

**Functions answer at once with an `Error`.** `None` means "request sent", not "accepted": the real outcome arrives as an event.

| Piece | File | What it is for |
|---|---|---|
| `Session` | `session.h` | lobby, teams, chat, voice, messages, reconnection |
| `LanDirectory`, `QuickMatch` | `directory.h` | looking for lobbies, the "Play" button |
| `Party` | `party.h` | friends who stay together from one lobby to the next |
| `ChatRules`, `WordFilter` | `chat.h` | who hears whom, and how loud |
| `LagCompensator`, `ActionGuard`, `InterestGrid`, `DeltaList` | `gameplay.h` | tools for the match |
| `BalanceTeams` | `teams.h` | equal teams |
| `NetHost` | `net_host.h` | connections only, for who wants to build something else |
| `SimNetwork` | `sim_network.h` | a fake, bad network, for testing |

Each piece can be used alone.

## 2. The first ten minutes

To add the core to a C++17 project: put `core/include` among the header folders and compile the files in `core/src`. There are no other dependencies (on Windows `ws2_32` and `bcrypt` are linked by themselves). With CMake: `add_subdirectory(OnlineForAll)` and `target_link_libraries(game ofa)`.

This is a whole program. Start it twice: the first opens the lobby, the second finds it.

```cpp
#include "ofa/ofa.h"
#include <cstdio>
#include <thread>

int main()
{
	ofa::SessionConfig config;
	config.net.gameId = "my-game";      // different games never see each other

	ofa::Session session(ofa::OpenUdpSocket(ofa::DefaultPort, ofa::DefaultPortCount), config);
	ofa::LanDirectory directory(ofa::OpenUdpSocket(0), config.net.gameId);
	ofa::QuickMatch quick(session, directory);

	ofa::QuickMatchRequest play;
	play.me.id = ofa::MakePlayerId(ofa::MakePlayerSecret());
	play.me.name = "Anna";
	play.create.name = "Anna's lobby";
	quick.Start(play);                       // finds a lobby, or opens one

	for (;;)                                 // the loop of the game
	{
		const uint64_t now = ofa::SteadyNowMs();
		session.Update(now);
		quick.Update(now);

		ofa::Event e;
		while (session.PollEvent(e))
		{
			if (e.type == ofa::EventType::Joined) { session.SendChat(ofa::channels::All, "Hello!"); }
			if (e.type == ofa::EventType::Chat) { std::printf("%s: %s\n", e.chat.fromName.c_str(), e.chat.text.c_str()); }
		}
		std::this_thread::sleep_for(std::chrono::milliseconds(16));
	}
}
```

`OpenUdpSocket` returns null if all the ports are taken: in a real game check it before creating the `Session`. A longer example, with a keyboard, is in `examples/console/main.cpp`.

In the next pieces `session` is this session.

## 3. Who the player is

Every person has a number, always the same. It comes from a secret of 16 bytes that the game makes the first time and keeps in a file on the player's computer.

```cpp
ofa::Bytes secret = LoadFile("player.key");  // your function
if (secret.size() != 16)
{
	secret = ofa::MakePlayerSecret();
	SaveFile("player.key", secret);
}
ofa::LocalPlayer me;
me.id = ofa::MakePlayerId(secret);
me.name = "Anna";
me.attributes["level"] = "12";             // whatever the others should see
```

The number is for recognising people (mute, ban), not for proving who they are: a dishonest player can claim somebody else's. If the game is on Steam or Epic, put the platform's proof in `me.ticket` and check it on the host:

```cpp
config.verifyIdentity = [](const ofa::LocalPlayer& who, const ofa::Address&)
{
	return PlatformTicketIsGood(who.id, who.ticket);  // your function
};
```

The answer must be immediate. If the platform answers later, accept and then use `Kick`.

Double names are fixed by themselves (`Anna`, `Anna (2)`).

## 4. Open, search, enter

### Open

```cpp
ofa::LobbySettings lobby;
lobby.name = "Friday night";
lobby.mode = "assault";
lobby.map = "lodge";
lobby.maxPlayers = 10;                       // from 2 to 64, host and bots included
lobby.teams = 2;                             // 0: no teams
lobby.visibility = ofa::Visibility::Private; // found only with the code
lobby.password = "kitten";                    // "" = none
lobby.requireReady = true;                   // no start until everybody is ready
lobby.attributes["language"] = "en";
if (session.Host(lobby, me) == ofa::Error::None)
{
	ShowCode(session.GetLobby().code);       // six characters, easy to read aloud
}
```

### Search

```cpp
directory.Search();           // the public lobbies
directory.Search("K7M2QP");   // the one with this code, private too
```

Results grow for a second or two. Every frame call `directory.Update(now)` (or `quick.Update(now)`, which already does it) and read:

```cpp
directory.Update(now);
for (const ofa::LobbyListing& l : directory.GetResults())
{
	DrawRow(l.name, l.players, l.maxPlayers, l.pingMs, l.hasPassword, l.IsJoinable());
}
```

`LanDirectory` looks in the **local network**. Searching the internet needs a list that lives on the internet: see [15](#15-changing-or-replacing-the-pieces).

### Enter

```cpp
session.Join(directory.GetResults()[0].address, me, "kitten");

ofa::Address typed;                          // or an address typed by hand
if (ofa::ParseAddress("192.168.1.20", ofa::DefaultPort, typed)) { session.Join(typed, me); }
```

The answer is `Joined`, or `JoinFailed` with the reason. The password never travels: the player proves they know it.

Across the internet it works only if the host has opened the UDP port (47700) on their router, or with a network such as Steam or EOS in place of the socket.

### The "Play" button

```cpp
ofa::QuickMatchRequest play;
play.me = me;
play.create = lobby;                         // what the lobby will be like, if none is found
play.required["language"] = "en";              // must be the same
play.preferred["experience"] = "high";       // better if the same, for the first 3 seconds
quick.Start(play);
```

`mode` and `map` of `create` also say what is looked for (empty: anything). If a lobby refuses, `QuickMatch` tries the next; after 6 seconds it opens one. `quick.GetState()` says where it is, `quick.Cancel()` gives up.

## 5. Inside the lobby

```cpp
for (const ofa::Member& m : session.GetMembers())
{
	DrawPlayer(m.name, m.team, m.ready, m.host, m.bot, m.connected, m.pingMs);
}
session.SetReady(true);
session.SetTeam(1);
session.SetAttribute("operator", "Bora");   // "" removes it
```

Host only:

```cpp
session.MovePlayer(player, 0);
session.Balance("level");                  // equal in size and in the number held by "level"
session.Kick(player);
session.Ban(player);                         // cannot come back while this lobby exists
ofa::PlayerId bot = 0;
session.AddBot("Bot Rob", 1, &bot);
session.RemoveBot(bot);
lobby.map = "harbour";
session.ChangeSettings(lobby);
```

The others can vote: `session.VoteKick(player)`. More than half of the others must agree; the host cannot be voted out.

Bots are taken places: making them play is up to the game.

## 6. The match

OnlineForAll keeps people together; **the match itself is made by the engine**, with its own replication, or by the game with [messages](#10-messages-of-the-game). The host says "go" and gives everybody the way there, up to 1024 bytes of your choice:

```cpp
session.StartMatch("harbour;seed=42;7777");    // host
```

Everybody receives `MatchStarted` with that text; who comes in later finds it in `GetLobby().matchData`. At the end, `session.EndMatch()`: back in the lobby, still together, and everybody "not ready" again.

During the match the lobby stays alive: chat, voice, kicks and reconnections go on. That is why `Update` must be called while a map loads too. If loading blocks the game, raise `config.net.timeoutMs` above your longest loading time.

For moments that must be the same for all, use the common clock: `session.GetHostTime()` is equal for everybody within a few milliseconds.

## 7. Chat

```cpp
session.SendChat(ofa::channels::All, "Good luck");
session.SendChat(ofa::channels::Team, "Going left");
session.SendChat(ofa::channels::Private, "See you later", player);
session.SendChatLine("/t going left", ofa::channels::All);  // what the player typed
```

| Channel | Chosen by typing | Who receives it |
|---|---|---|
| `All` | `/a` | everybody |
| `Team` | `/t` | the team |
| `Group` | `/g` | friends with the same `group` |
| `Nearby` | `/n` | who is near enough |
| `Private` | `/w Name` | one person |

Messages arrive as the `Chat` event, to who wrote them too. The text is already clean: no control characters, no marks that turn the writing around. Show it as plain text, not inside a format that reads codes.

**Who must not receive a message really does not receive it.** The host decides: a cheating program cannot read the other team's chat (unless it is the host's).

### Ready-made phrases

They cost a few bytes and everybody reads them in their own language:

```cpp
session.SendQuick(ofa::channels::Team, PhraseEnemyAt, RoomKitchen);
// the receiver: e.chat.kind == MessageKind::Quick, e.chat.quickId, e.chat.quickValue
```

### Rules, filters, commands

```cpp
config.chat.lifeRule = ofa::LifeRule::Separated; // who is out talks only to who is out
config.maxChatCharacters = 200;
config.chatPerSecond = 1;                        // on average
config.chatBurst = 5;                            // how many in a row

ofa::WordFilter filter;
filter.Add("badword");
config.textFilter = [filter](ofa::PlayerId, std::string& text) { text = filter.Apply(text); return true; };
```

```cpp
session.OnCommand = [&](const std::string& name, const std::string&)
{
	if (name == "ready") { session.SetReady(true); return true; }
	return false;                                // unknown
};
```

Between rounds everybody may talk to everybody: `session.GetChatRules().open = true` (on the host).

### A channel of yours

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
	return HasRadio(from.id) && HasRadio(to.id) ? 1.0 : 0.0;   // the game has the last word
};
```

Channels must be configured the same on every computer.

### Mute and report

```cpp
session.Mute(player, true, true);                // text, voice: only for me
session.Report(player, "insults");               // the host gets Reported with the last messages
```

## 8. Nearby chat

The host must know where the players are. About ten times a second:

```cpp
for (const ofa::Member& m : session.GetMembers())
{
	ofa::Presence p;
	p.position = MouthOf(m.id);                  // your function, in the unit of your game
	p.placed = true;
	p.alive = IsInPlay(m.id);
	session.SetPresence(m.id, p);
}
```

From then on, text and voice on the `Nearby` channel reach only who is near, with the right volume in `e.volume`.

```cpp
session.SendChat(ofa::channels::Nearby, "Quiet, they are here", 0, ofa::Loudness::Whisper);

config.chat.proximity.whisper = { 100, 400 };    // full up to 100, silent from 400
config.chat.proximity.normal = { 300, 1500 };    // the defaults are centimetres: change them for metres
config.chat.proximity.shout = { 800, 4000 };
config.chat.proximity.falloff = 1.5;             // higher: it fades sooner
config.chat.proximity.hearOpponents = true;      // opponents hear too
config.chat.occlusion = [](const ofa::Vec3& mouth, const ofa::Vec3& ear)
{
	return WallBetween(mouth, ear) ? 0.35 : 1.0; // walls muffle
};
```

A player can listen from somewhere else (a camera, a drone):

```cpp
p.ear = DronePosition(player);
p.earElsewhere = true;
```

`occlusion` is called only for who is in range, and voice remembers the answer for 100 ms, so it can afford a collision check.

## 9. Voice

The core **carries** the voice and decides who hears it. Microphone, compression and loudspeaker belong to the engine. In Unreal they are already connected; elsewhere you need a library such as Opus and the engine's audio.

```cpp
session.SendVoice(ofa::channels::Team, opusPacket);   // a packet every 20-100 ms, 900 bytes at most
```

The receiver gets the `Voice` event: `e.player`, `e.data` as it was sent, `e.volume`. Packets may be lost or out of order: keep a small delay (60-100 ms) before playing them.

The bandwidth is the host's: at 32 kbit/s each, one person talking to nine costs the host about 300 kbit/s of upload.

## 10. Messages of the game

For all that the engine does not replicate: choosing characters, voting the map, or a whole game if it is simple.

```cpp
ofa::ByteWriter w;
w.U8(3).U32(42).Str("north door").F32(0.5f);
session.SendToHost(1, w.Data);                                       // from the player
session.SendTo(player, 1, w.Data);                                   // from the host to one
session.SendToAll(2, w.Data, ofa::Delivery::Unreliable);             // to all, fast but without promise
```

The receiver reads with the same calls, in the same order:

```cpp
if (e.type == ofa::EventType::GameMessage && e.channel == 1)
{
	ofa::ByteReader r(e.data);
	const int kind = r.U8();
	const uint32_t item = r.U32();
	const std::string place = r.Str(64);         // 64 bytes at most
	const float when = r.F32();
	if (r.Done()) { Use(e.player, kind, item, place, when); }
}
```

`Done()` is true only if everything was read and nothing is left: check it **always**, because data may come from a cheating program. And remember that it only means "well written", not "allowed".

- `Reliable`: arrives for certain and in order, up to 64 KB. For what matters.
- `Unreliable`: may be lost; up to about 1000 bytes. For what is sent again and again, like positions.

## 11. Connections that fall

There is nothing to do. If the network falls, the player gets `Reconnecting` and tries again by itself; the place is kept for `keepPlaceMs` (60 seconds). On return comes `Reconnected`, with the same team and attributes. Meanwhile the others see `connected == false`.

Only the computer that went out can come back: it has a secret token, the name is not enough.

```cpp
config.keepPlaceMs = 120000;
config.net.timeoutMs = 10000;                    // silence after which the connection is lost
config.hostMigration = true;                     // if the host leaves, somebody else takes the lobby
```

With `hostMigration` the **lobby** goes on with who has been there longest (`HostChanged` event). The match in progress does not: its state was on the computer that left. Also, everybody knows everybody's network address: leave it off among strangers.

## 12. Friends: the party

`Party` is a small private session of its own, that stays while you go from lobby to lobby.

```cpp
ofa::Party party(ofa::OpenUdpSocket(ofa::DefaultPort, ofa::DefaultPortCount), config);
party.Create(me);                                // the leader; friends enter with party.Join
// ...the leader enters a lobby, then:
party.Bring(session.GetHostAddress());
```

```cpp
party.Update(now);                               // everybody, every frame
ofa::Party::Invitation go;
if (party.TakeInvitation(go))
{
	me.group = party.GetGroup();                 // same team, and the Group channel
	session.Join(go.lobby, me, go.password);
}
```

If the leader **hosts** the lobby, pass an address of this computer with the session's port: the friends will use the address by which they already see the leader.

```cpp
ofa::Address here;
ofa::ParseAddress("127.0.0.1", session.GetPort(), here);
party.Bring(here);
```

## 13. Tools for the match

They also work without a `Session`, with any network.

### Lag compensation

Who shoots sees the others where they were some tens of milliseconds ago. The server remembers positions and checks the shot at that moment.

```cpp
ofa::LagCompensator lag(250);                    // back 250 ms at most
// 30-60 times a second:
lag.Record(player, now, { { ofa::HitShapeKind::Sphere, HeadOf(player), {}, { 12, 0, 0 }, TagHead },
                          { ofa::HitShapeKind::Capsule, ChestOf(player), {}, { 30, 0, 60 }, TagBody } });
// when a shot arrives:
for (const ofa::RewindHit& hit : lag.Raycast(shotTime, now, origin, direction, 10000, shooter))
{
	Damage(hit.entity, hit.tag == TagHead ? 100 : 30);
	break;                                       // the first is the nearest
}
```

It knows nothing about walls: check them yourself, now, before dealing damage. After a teleport, `lag.Reset(player)`. With 10 players of 16 shapes a shot costs about 10 microseconds.

### Impossible requests

```cpp
ofa::ActionGuard guard;
ofa::ActionRule rifle;
rifle.intervalMs = 60000.0 / 700;                // 700 rounds a minute
rifle.maxDistance = 200;                         // from where the server believes they are
guard.SetRule(ActionShoot, rifle);

switch (guard.Check(player, ActionShoot, now, Distance(origin, HeadOf(player))))
{
case ofa::Verdict::Allow: Shoot(player); break;
case ofa::Verdict::Deny: break;                  // it happens, on a bad network
case ofa::Verdict::Disconnect: session.Kick(player); break;
}
```

### What is worth sending

```cpp
ofa::InterestGrid grid(2000);
grid.Set(player, HeadOf(player));
std::vector<uint64_t> near8 = grid.Query(origin, 8000);
```

### Lists that stay the same

Holes in walls, doors, things on the ground: only changes are sent, and who comes late receives everything.

```cpp
ofa::DeltaList doors;                            // server
doors.Set(12, { 1 });
session.SendTo(player, 5, doors.MakeDelta(0));   // 0: everything; otherwise the last revision sent

ofa::DeltaList mine;                             // the others
std::vector<uint32_t> changed;
if (mine.ApplyDelta(e.data, &changed)) { for (uint32_t id : changed) { RedrawDoor(id); } }
```

### Equal teams

```cpp
std::map<ofa::PlayerId, int> teams = ofa::BalanceTeams({ { 1, 0, 50 }, { 2, 7, 30 }, { 3, 7, 40 }, { 4, 0, 10 } }, 2);
```

## 14. Trying a bad network

`SimNetwork` is a fake network in memory: several computers in one program, with delays, losses and cuts on command. The same seed always gives the same story, so an error can be seen again.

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
	if (i == 500) { network.SetOffline(2, true); }           // pulls the cable
}
```

## 15. Changing or replacing the pieces

| I want | I touch |
|---|---|
| to play over the internet without opening ports | an `IDatagramSocket` over Steam Networking or EOS P2P |
| to look for lobbies over the internet | an `IDirectory` over EOS, Steam or your own site |
| safe identities | `SessionConfig::verifyIdentity` |
| to encrypt the traffic | an `IDatagramSocket` that encrypts and then uses the real one |
| other chat rules | `ChatRules::custom`, `channels`, `occlusion` |
| another word filter | `SessionConfig::textFilter` |

A socket is four functions:

```cpp
class MySocket : public ofa::IDatagramSocket
{
public:
	bool Send(const ofa::Address&, const uint8_t*, size_t) override { return true; }        // may be lost
	bool Receive(ofa::Address&, ofa::Bytes&) override { return false; }                     // never block
	bool Broadcast(uint16_t, uint16_t, const uint8_t*, size_t) override { return false; }   // if there is none
	uint16_t GetPort() const override { return 0; }
};
```

`Address` is two 64-bit numbers: put the platform's identifier there. A packet is at most 1200 bytes. All the rest (reliability, order, reconnection, chat) keeps working unchanged.

These adapters are **not included**.

## 16. All the events

| Event | When | Fields |
|---|---|---|
| `Joined` | we are in, the members are known | |
| `JoinFailed` | we did not get in | `error` |
| `Left` | we are out | `error` (`None`: we chose it) |
| `Reconnecting`, `Reconnected` | the connection fell, came back | |
| `HostChanged` | a new host | `player` |
| `LobbyChanged` | name, map, rules, phase | |
| `PlayerJoined`, `PlayerLeft`, `PlayerChanged` | people | `player` |
| `MatchStarted` | go | `text` = `matchData` |
| `MatchEnded` | back to the lobby | |
| `Chat` | a message | `chat` |
| `Voice` | a voice packet | `player`, `channel`, `volume`, `data` |
| `GameMessage` | a message of the game | `player`, `channel`, `data` |
| `Refused` | the host said no | `error` |
| `Reported` (host) | a report | `player` reported, `other` by whom, `text` |
| `Suspicious` (host) | a player sends what no honest game sends | `player` |

## 17. All the errors

`ToString(error)` gives the name, handy as a key for translations.

| Error | Meaning | What to do |
|---|---|---|
| `InvalidArgument` | a value out of limits | check the call |
| `InvalidState` | not now: for instance you are not in a lobby | check `GetState()` |
| `NotHost` | only the host can | hide the button from the others |
| `NetworkUnavailable` | the network does not answer, or the port is taken | |
| `Timeout` | no answer | wrong address, or a firewall |
| `VersionMismatch` | different versions of the game | update |
| `LobbyFull` | no room, in the lobby or in the team | |
| `WrongPassword`, `Banned`, `Kicked` | as the name says | |
| `AlreadyInLobby` | somebody with this number is already in | two copies with the same secret |
| `NotFound` | no such player or lobby | |
| `MatchInProgress` | the match has started | |
| `RateLimited` | too many messages in a short time | |
| `Rejected` | a rule of the game refused it | |
| `HostLeft` | the host closed | |
| `Flood`, `Protocol` | too much data, or damaged | |
| `NotAllowed` | the rules of the lobby forbid it | |
| `SendFailed` | it did not leave | |
| `Cancelled` | given up | |
| `AuthFailed` | `verifyIdentity` said no | |
| `NotReady` | somebody is not ready | |
| `ConnectionLost` | fallen, and coming back did not work | |

## 18. Limits

| | |
|---|---|
| players in a lobby | 64 |
| name of the player, of the lobby | 32 and 48 characters |
| attributes | 16 per player and per lobby; key 32 bytes, value 128 |
| `mode`, `map` | 64 and 128 bytes |
| `matchData` | 1024 bytes |
| reliable message | 64 KB (`maxMessageBytes`) |
| unreliable message | about 1000 bytes |
| voice packet | 900 bytes |
| ports | 47700-47707 UDP |

Different versions of the protocol refuse each other by themselves. When you change your own messages, raise `config.net.gameVersion`.

## 19. When something is wrong

**The lobby is not found.** Same `gameId`, same network? Guest Wi-Fi and many school and office networks isolate computers. Windows asks for permission at the first start: if it was denied, grant it in the firewall settings. Try typing the address: if that works, it is the search that is blocked.

**Nobody gets in from the internet.** Without an open port on the router that is normal. Some providers give no public address: there you need a network such as Steam or EOS.

**Players drop while the map loads.** `Update` is not being called: raise `timeoutMs`.

**`AlreadyInLobby` when trying two copies on the same computer.** They read the same secret: give the second another one.

**Nobody hears nearby chat.** `SetPresence` must be called **on the host**, with `placed = true`, and distances must be in the unit of the game.

**`Host` answers `InvalidArgument`.** From 2 to 64 players, a name that is not empty, `me.id` not 0.

**Symbols are missing when linking inside an engine.** `OFA_API` must be defined as the module's export macro; if that macro lives in a header, name it with `OFA_CONFIG_HEADER`.
