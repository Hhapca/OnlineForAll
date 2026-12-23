# Unity, Godot and other engines

The core is C++ without an engine. Who does not use C++ goes through the library `OnlineForAll.dll` and its C interface, [`ofa_c.h`](../../core/include/ofa/ofa_c.h).

```powershell
.\tools\build.ps1 -Shared
```

The library is `build\release\OnlineForAll.dll` (64-bit Windows). For other systems build it with CMake on that system (see [what has been tried](4-SECURITY_AND_LIMITS.md#what-has-been-tried)).

| Language or engine | How | Tried |
|---|---|---|
| C++ | the core, directly | yes |
| C | `ofa_c.h` | yes |
| C# | `bindings/csharp/OnlineForAll.cs` | yes, on .NET Framework |
| Unity | the same C# file | not in the Unity editor |
| Godot .NET | the same C# file | not in Godot |
| Godot GDScript, Rust, Python, Lua | through the C interface | no |

## Unity

1. Copy `OnlineForAll.dll` to `Assets/Plugins/x86_64/` and `OnlineForAll.cs` to `Assets/Scripts/`.
2. Put this component on an object of the first scene:

```csharp
using UnityEngine;
using OnlineForAll;

public class Online : MonoBehaviour
{
    public static Session Session { get; private set; }
    ulong myId;

    void Awake()
    {
        if (Session != null) { Destroy(gameObject); return; }
        DontDestroyOnLoad(gameObject);
        Application.runInBackground = true;          // or changing window drops the connection
        Session = new Session(new Config { GameId = "my-game", NearbyFull = 3, NearbyMax = 15 });

        string path = System.IO.Path.Combine(Application.persistentDataPath, "player.key");
        byte[] secret = System.IO.File.Exists(path) ? System.IO.File.ReadAllBytes(path) : null;
        if (secret == null || secret.Length != 16)
        {
            secret = Session.MakeSecret();
            System.IO.File.WriteAllBytes(path, secret);
        }
        myId = Session.PlayerId(secret);
    }

    public void HostGame() { Report(Session.Host(new LobbySettings { Name = "My lobby" }, myId, "Anna")); }
    public void FindGames() { Report(Session.Search("")); }
    public void JoinFirst()
    {
        var found = Session.GetListings();
        if (found.Count > 0) { Report(Session.Join(found[0].Address, myId, "Bruno", "")); }
    }
    void Report(Error e) { if (e != Error.None) { Debug.LogWarning("Online: " + e); } }

    void Update()
    {
        Session.Update();
        OnlineForAll.Event e;                        // Unity has an Event too
        while (Session.Poll(out e))
        {
            if (e.Type == OnlineForAll.EventType.Chat) { Debug.Log(e.PlayerName + ": " + e.Text); }
            if (e.Type == OnlineForAll.EventType.MatchStarted) { Debug.Log("Go: " + e.Text); }
        }
    }

    void OnApplicationQuit() { if (Session != null) { Session.Dispose(); Session = null; } }
}
```

The match: with Netcode for GameObjects, Mirror or another one. Put that network's address and port in `StartMatch`, and everybody connects on `MatchStarted`. For a simple game `Send` and the `GameMessage` event are enough.

## Godot .NET

The same C# file; the DLL goes next to the executable, or in the project folder when running from the editor. Call `Update()` and `Poll` in `_Process`.

## Through the C interface

Four rules:

- texts are UTF-8, ended by zero;
- `struct_size` must hold the size of the structure: this lets the library grow without breaking old programs;
- pointers inside an event are valid until the next call: copy what you need;
- one session, one thread.

```c
ofa_config c = { 0 };
c.struct_size = sizeof(c);
c.game_id = "my-game";
c.keep_place_ms = 60000;
c.hear_opponents = 1;
ofa_session* s = ofa_create(&c);      /* null: no free port */

/* every frame */
ofa_update(s, ofa_now_ms());
ofa_event e;
while (ofa_poll(s, &e)) { if (e.type == OFA_CHAT) { printf("%s: %s\n", e.player_name, e.text); } }

ofa_destroy(s);
```

A complete example is `tests/test_c_api.c`.

**What is missing in C and C#**, and is only in C++: Quick Match, Party, custom channels and callbacks (text filter, walls, identity check), changing the rules of an open lobby, the attributes of other players, the tools for the match.
