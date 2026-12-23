# Security and limits

To be read before releasing a game.

## What it protects

- **Damaged or invented packets** do not crash the program: every piece of data is checked before use, and the tests send thousands of them with the memory error checker on.
- **Who floods** with packets is limited, then disconnected.
- **False addresses**: a connection starts only after the address has proved to be real. Answers to searches are never bigger than the questions, so they are useless for attacking others.
- **The lobby password** does not travel: one proves to know it.
- **The place of who fell** is protected by a random token.
- **Chat that is not for you does not reach you.** The host decides.
- **Who is not the host** cannot change other people's team, kick, start or end the match.

## What it does NOT protect

**The traffic is not encrypted.** Who controls the network (a public Wi-Fi, for instance) can read chat, voice and the reconnection token, and who can manipulate packets can take somebody's place. Never send account passwords, personal data or payments. If you need encryption, it goes underneath, with an `IDatagramSocket` (Steam and EOS networks already encrypt). The password given to `Party::Bring` can be read.

**The host can cheat.** The hosting computer knows and decides everything. Fine among friends; for rankings or tournaments you need a server of your own.

**On the local network identity is a given word.** Without `verifyIdentity`, a cheating program can claim somebody else's number, and who was banned can come back with a new number from another address.

**The host sees the network address** of who enters, and they see the host's. With host migration everybody sees everybody's.

**The attributes of a public lobby** can be seen by anyone on the network.

**It is not an anti-cheat.** `ActionGuard` and lag compensation help the server not to believe the impossible; they do not find who aims with a program.

Chat between people also brings duties: reports, muting, minimum age, platform rules. The tools are there (`Mute`, `Report`, `textFilter`); the rules are yours.

## What is not included

- Playing over the internet **without opening ports** on the router: it needs Steam, EOS or a relay server. The place to connect them is there, the adapter is not.
- Searching lobbies over the internet.
- Accounts, platform friends, rankings, progress, purchases.
- Replication of the match: the engine does it.
- Moving the **match** to another host.
- Voice outside Unreal: it is carried, but microphone and audio must be connected.
- IPv6, and versions for the browser.

## What has been tried

| | |
|---|---|
| 34 automatic tests of the core on Windows, with the memory error checker too | yes |
| simulated networks with delays, losses, doubles and cuts | yes |
| two programs on the same computer, over real sockets | yes |
| C and C# interface with the DLL | yes |
| plugin in an empty Unreal 5.7 project: a match between two copies on the same computer | yes |
| two different computers, Wi-Fi, internet | **no** |
| microphone and loudspeakers | **no** |
| Unity editor and Godot | **no** |
| macOS, consoles, phones | **no** |
| Linux and `CMakeLists.txt` (core) | yes, on the computers of GitHub |
| packaged Unreal game, without the editor | **no** |
| Unreal dedicated server | **no** |

This is version 0.1.0, the first. Before a real release it must be tried between different computers and with real people.
