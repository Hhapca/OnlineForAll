# OnlineForAll in Unreal

A plugin for Unreal Engine 5.7, for Blueprint and C++. It depends on no game: it is tried in an empty project (`unreal/TestProject`).

**Who does what.** OnlineForAll finds the people, keeps them together, brings them into the match and lets them talk. The match itself (movement, shots, score) uses **Unreal's normal replication**: if your game does not replicate its things yet, the plugin does not do it for you.

## 1. Installation

1. Prepare the plugin (it joins the core and the Unreal part):

   ```powershell
   .\tools\package_unreal.ps1 -To C:\MyGame\Plugins
   ```

2. Regenerate the project files and compile. The project needs C++: if it is Blueprint only, add any C++ class from the editor.
3. If you use C++, add `"OnlineForAll"` to the modules in your `.Build.cs`.
4. Open **Project Settings > Plugins > OnlineForAll** and choose at least **Game Id** and **Lobby Map**.

To update it, run the same command again. Changes made to the plugin inside the game are replaced: make them in the repository.

## 2. A lobby in five minutes (Blueprint)

Everything goes through **Get Game Instance Subsystem → OnlineForAll Subsystem**. It lives as long as the game, so the lobby and the chat stay from one map to the next.

1. In the menu, at the start: **Set Player Name**, then bind **On Joined**, **On Join Failed**, **On Players Changed**, **On Chat**.
2. *Play* button: **Quick Match**, with the settings of the lobby to open if none is found.
   *Create* button: **Host Lobby**. *Code* button: **Join By Code**.
3. *On Players Changed*: empty the list and fill it again with **Get Players** (name, team, ready, ping).
4. Text box, when Enter is pressed: **Send Chat Line**. *On Chat*: add a line.
5. *Ready* button: **Set Ready**. *Go* button, only if **Is Host**: **Start Match**.

In **Map** write the name of the map as for Open Level: `/Game/Maps/Harbour`.

### The same in C++

```c++
#include "OnlineForAllSubsystem.h"

UOnlineForAllSubsystem* Online = GetGameInstance()->GetSubsystem<UOnlineForAllSubsystem>();
Online->SetPlayerName(TEXT("Anna"));
Online->OnJoined.AddDynamic(this, &UMyMenu::HandleJoined);     // functions with UFUNCTION()
Online->OnChat.AddDynamic(this, &UMyMenu::HandleChat);

FOFALobbySettings Lobby;
Lobby.Name = TEXT("Friday night");
Lobby.Map = TEXT("/Game/Maps/Harbour");
Lobby.MaxPlayers = 10;
const EOFAError Error = Online->QuickMatch(Lobby);
```

## 3. What happens with Start Match

1. The host opens the map as a server (`?listen`).
2. Every player gets a secret **ticket**, valid only for them.
3. Everybody is brought to the server; the ticket says who they really are.
4. On the server comes **On Player Entered** with the player's number: from here **Get Player Id Of** and **Get Controller Of** work.

Who is not in the lobby is turned away (**Only Members**). Who enters the lobby after the start is brought in. With **End Match** everybody goes back to the **Lobby Map**, still together.

The team chosen in the lobby is read on the server, for instance in your GameMode:

```c++
void AMyGameMode::HandlePlayerEntered(int64 PlayerId)   // bound to OnPlayerEntered
{
	UOnlineForAllSubsystem* Online = GetGameInstance()->GetSubsystem<UOnlineForAllSubsystem>();
	FOFAPlayer Player;
	if (Online->GetPlayer(PlayerId, Player))
	{
		SpawnInTeam(Online->GetControllerOf(PlayerId), Player.Team);
	}
}
```

Bind the event in the GameMode's `InitGame`: the host itself enters very early, and later you would miss it.

**Do you travel by yourself?** Turn **Travel** off in the settings: Start Match and End Match then give only the events.

There are two ports: OnlineForAll's (47700 UDP) and Unreal's (7777 UDP). To play over the internet without a platform network, both must be open on the host's router.

## 4. Chat and nearby chat

**Send Chat** with the channel *All, Team, Group, Nearby, Private*; **Send Quick** for ready-made phrases. The text in **On Chat** is already clean, but show it in a **Text Block**, not in a Rich Text.

For nearby chat there is nothing to do: during the match the plugin reads the position of the characters on the server. In the settings you choose the distances of whisper, normal voice and shout, whether opponents hear, and how much gets through walls (Visibility channel).

On the server you can also say:

| Function | When |
|---|---|
| **Set In Play** (player, no) | they are out: they talk only to who is out, by the **Life Rule** |
| **Set Chat Open** (yes) | between rounds everybody hears everybody |
| **Set Ear** (player, actor) | they listen from a camera or a drone; empty: from the body again |

## 5. Voice

**Start Talking** (channel, loudness) opens the microphone, **Stop Talking** closes it: bind them to the push-to-talk key. **Is Talking** is for the icon next to the name. Voice on the *Nearby* channel comes from the direction of who speaks.

It uses Unreal's own capture and Opus codec (the *Voice* module), which the plugin turns on by itself. The microphone is never opened unless you call Start Talking.

The encoding is tested automatically; **a real microphone and real loudspeakers are for you to try**, with two computers. Use headphones: there is no echo cancellation.

## 6. Lag compensation

Who shoots sees the others where they were a moment ago. With **OFA Lag Compensation** (a world subsystem) the server checks the shot at that moment.

```c++
#include "OnlineForAllLagCompensation.h"

// Character, BeginPlay (does nothing on clients)
GetWorld()->GetSubsystem<UOFALagCompensation>()->Register(this);

// The client that shoots: sends the moment too
ServerShoot(Start, Direction, GetWorld()->GetSubsystem<UOFALagCompensation>()->GetShotTime());

// Server
void AMyCharacter::ServerShoot_Implementation(FVector_NetQuantize Start, FVector_NetQuantizeNormal Direction, double Time)
{
	// 1. is the request possible? rate of fire, ammunition, and Start near to where the server knows we are
	// 2. the walls, now
	FHitResult Wall;
	const float Range = 10000.f;
	const bool bWall = GetWorld()->LineTraceSingleByObjectType(Wall, Start, Start + Direction * Range, ECC_WorldStatic);
	// 3. the people, as they were
	for (const FOFARewindHit& Hit : GetWorld()->GetSubsystem<UOFALagCompensation>()->ConfirmShot(Time, Start, Direction, bWall ? Wall.Distance : Range, this))
	{
		UGameplayStatics::ApplyDamage(Hit.Actor, Hit.Bone == TEXT("head") ? 100.f : 30.f, GetController(), this, nullptr);
		break; // the first is the nearest
	}
}
```

The body parts are those of the mesh's **Physics Asset**, with the name of the bone. Without one, the capsule is used. On a server without a screen set the mesh to **Always Tick Pose and Refresh Bones**, or the bones stay still.

`Max Rewind Seconds` (0.25) limits the advantage of who has a slow connection.

## 7. Messages outside the match

In the lobby there is no Unreal replication yet. To vote a map or choose a character: **Set Attribute** (everybody sees it, it stays) or **Send Game Message** and **On Game Message** (bytes of your choice, channels 0-199).

## 8. Trying it alone

Start two copies of the game on the same computer, outside the editor:

```powershell
& "C:\Program Files\Epic Games\UE_5.7\Engine\Binaries\Win64\UnrealEditor.exe" "C:\MyGame\MyGame.uproject" -game -windowed -ResX=960 -ResY=540
```

In development builds the second copy gets another identity by itself. In Shipping it does not: two copies on the same computer are the same person.

The plugin's own test compiles the empty project and makes two copies play: search, lobby, match, nearby chat, a compensated shot, a cut connection and the return, end of the match.

```powershell
.\tools\test_unreal.ps1
```

## 9. Settings

| Setting | Default | |
|---|---|---|
| Game Id | name of the project | different games do not see each other |
| Game Version | 1 | raise it when two versions cannot play together |
| Port | 47700 | this one or one of the next 7 |
| Timeout Seconds | 30 | more than your longest loading |
| Keep Place Seconds | 90 | the place of who fell is kept |
| Host Migration | no | the lobby goes on if the host leaves; the match does not |
| Travel | yes | Start/End Match also change map |
| Lobby Map | default map | where everybody returns |
| Only Members | yes | only the lobby's members enter the server |
| Chat, Nearby chat, Voice | | see above |

Every function answers with an **EOFAError**; the meanings are in the [table of errors](1-GUIDE.md#17-all-the-errors).

## 10. Dedicated server

The plugin needs no screen, but the engine downloaded from the Launcher **cannot compile** a dedicated server: Unreal's source from GitHub is needed. The server opens the lobby with Host Lobby and takes a place like any member. This has not been tried.

## 11. When something is wrong

**`the core is missing` while compiling.** You copied `unreal/OnlineForAll` by hand: use `package_unreal.ps1`.

**"The map did not open as a server".** The name in *Map* is wrong, or the map is not in the package (Project Settings > Packaging > List of maps).

**Everybody is in the lobby but the match does not open.** The host's firewall blocks port 7777.

**The host gets no On Player Entered for itself.** The event was bound too late: see [3](#3-what-happens-with-start-match).

**Compiling runs out of memory.** Add `-MaxParallelActions=2 -NoUBA` to `Build.bat`, as `test_unreal.ps1` does.

## 12. Beyond the subsystem

`Online->GetSession()` gives the core's session, with everything in the [guide](1-GUIDE.md). Do not call `Update` or `PollEvent`: the plugin does. Message channels 200-255 are reserved.
