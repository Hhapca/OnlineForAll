# OnlineForAll

**Online play for any game.** Lobbies, quick match, chat, nearby chat, voice, reconnection and tools for a fair match, in plain C++ that depends on no engine. There is a ready plugin for Unreal Engine, a C# file for Unity and Godot, and a C interface for everything else.

[Leggi in italiano](README.it.md)

> Version 0.1.0. It passes its tests on Windows and Linux, on simulated bad networks and between programs on one computer. It has **not** been tried yet between different computers or over the internet: see [what has been tried](docs/en/4-SECURITY_AND_LIMITS.md#what-has-been-tried).

## What it does

| | |
|---|---|
| **Lobby** | up to 64 players, teams, ready, bots, password, six-character code, free attributes, kick, ban, vote |
| **Finding people** | list of lobbies on the local network, "Play" button that finds one or opens one, party of friends |
| **Chat** | everybody, team, friends, nearby, private; ready-made phrases, commands, filters, mute, report |
| **Nearby chat** | whisper, normal, shout; volume by distance, walls, cameras and drones, who is out does not talk to who is in |
| **Voice** | on the same channels, only to who may hear; microphone and audio already connected in Unreal |
| **When the network falls** | comes back by itself, with the place, the team and the attributes; optional change of host for the lobby |
| **For the match** | lag compensation, checks on impossible requests, interest management, lists sent by differences, equal teams |
| **For testing** | a fake network with delays, losses and cuts, repeatable |

It weighs little: the core is about 5,000 lines without dependencies, and needs no server.

## What it does not do

It does not replicate the match (the engine does), does not encrypt, and does not get through home routers: playing over the internet needs an open port, or a Steam/EOS adapter that is **not included** but has its place ready. Everything is in [Security and limits](docs/en/4-SECURITY_AND_LIMITS.md).

## Start

**C++**

```cpp
#include "ofa/ofa.h"

void Play()
{
	ofa::SessionConfig config;
	config.net.gameId = "my-game";
	ofa::Session session(ofa::OpenUdpSocket(ofa::DefaultPort, ofa::DefaultPortCount), config);
	ofa::LocalPlayer me;
	me.id = ofa::MakePlayerId(ofa::MakePlayerSecret());
	me.name = "Anna";
	session.Host({}, me);
	for (;;)
	{
		session.Update(ofa::SteadyNowMs());
		ofa::Event e;
		while (session.PollEvent(e)) { /* somebody came, wrote, left... */ }
	}
}
```

**Unreal 5.7**

```powershell
.\tools\package_unreal.ps1 -To C:\MyGame\Plugins
```

**Unity, Godot .NET, C#**

```powershell
.\tools\build.ps1 -Shared
```

**Try it now**, in two terminals:

```powershell
.\build\release\ofa_console.exe host Anna
```
```powershell
.\build\release\ofa_console.exe join Bruno
```

## Documentation

1. [Guide](docs/en/1-GUIDE.md): from the first ten minutes to every feature, events, errors
2. [Unreal](docs/en/2-UNREAL.md): Blueprint and C++
3. [Unity, Godot and other engines](docs/en/3-OTHER_ENGINES.md)
4. [Security and limits](docs/en/4-SECURITY_AND_LIMITS.md): before releasing
5. [Working on OnlineForAll](docs/en/5-DEVELOPMENT.md): how it is made, tests, adding things

## Folders

```
core/       the core: include/ofa (what you use) and src
unreal/     the plugin, and an empty project to try it
bindings/   C#
examples/   a lobby with chat in a terminal
tests/      automatic tests
tools/      build, check, package
docs/       guides, in English and Italian
```

## Licence

[MIT](LICENSE): use it in any game, commercial ones too. The one condition is to keep the copyright notice and the licence text with the code or the game that contains it. For instance, in the credits or in the file of third-party licences:

> OnlineForAll, Copyright (c) 2026 Hhapca, MIT licence

Changes to this repository are approved by its owner: see [how to propose one](CONTRIBUTING.md).
