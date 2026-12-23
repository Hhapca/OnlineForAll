# Working on OnlineForAll

## How it is made

```
          the game
  Unreal (subsystem) · C# · C · C++
-------------------------------------------
  Session      lobby, chat, voice, messages       Party, QuickMatch
  ChatRules    who hears whom                     LagCompensator, ActionGuard...
-------------------------------------------
  NetHost      connections, order, receipts, limits
-------------------------------------------
  IDatagramSocket    UDP · SimNetwork · (Steam, EOS)
  IDirectory         local network · (Steam, EOS, web)
```

Each layer knows only the one below. `NetHost` does not know what a lobby is; `Session` does not know what an engine is. **Nothing of a game or an engine ever enters the core.**

- **Connecting.** The client asks; the host answers with a cookie computed from the address, remembering nothing; the client sends it back; only then does a connection exist, with a 64-bit token.
- **Reliable messages.** Split into pieces of 1024 bytes, numbered, window of 64, sent again until confirmed.
- **State of the lobby.** The host sends a whole picture when something changes; the client compares it with its own and makes the events from it. There are no "small updates" that could drift apart.
- **Data from the network.** Read with `ByteReader`, which never goes past the end, and used only if `Done()`.

## Building and testing

You need Visual Studio 2022 with C++ (the Build Tools alone are enough).

| Command | What it does |
|---|---|
| `.\tools\build.ps1 -Test` | core, example, tests |
| `.\tools\build.ps1 -Asan -Test` | the same, with the memory error checker |
| `.\tools\build.ps1 -Test -Only Chat_` | only the tests with that name |
| `.\tools\build.ps1 -Shared` | `OnlineForAll.dll` too |
| `.\tools\test_csharp.ps1` | the C# file against the DLL |
| `.\tools\check_docs.ps1` | compiles the examples of the guides |
| `.\tools\test_unreal.ps1` | the plugin in an empty project, a match between two copies |

`test_unreal.ps1` needs about 2.5 GB of free memory. If Unreal is not in the usual folder, set `OFA_UE_ROOT`.

At every push to GitHub, `.github/workflows/check.yml` repeats the tests on Windows and Linux.

## Adding a test

A test is a function. `World` puts several players on a fake network:

```cpp
#include "../../tests/test.h"

TEST(Chat_TeamStaysInTheTeam)
{
	World w(7);                                  // same seed, same story
	w.Net.Conditions.loss = 0.1;
	CHECK(w.Fill(3));                            // three players in a lobby
	w.S[1]->SendChat(ofa::channels::Team, "hello");
	w.Run(1000);
	CHECK(w.Count(2, ofa::EventType::Chat) == 0); // number 2 is in the other team
}
```

## Rules

- C++17, no exceptions, no RTTI, no external libraries, no warnings (`/W4 /WX`).
- An error that is found first becomes a failing test, then a fix.
- The numbers of `Error`, channels and messages travel on the network: add at the end, never move them.
- If the format of the packets changes, raise `ProtocolVersion` in `net_host.cpp`.
- In the structures of `ofa_c.h` new fields go at the end.
- A new feature is also written in the guides, in both languages.

## Possible next steps

In order of usefulness: tests between different computers; an EOS or Steam adapter (internet without opening ports, real identities, encrypted traffic); a trial with a dedicated server; Quick Match and the match tools in C and C# too.
