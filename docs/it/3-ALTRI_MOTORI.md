# Unity, Godot e altri motori

Il nucleo è C++ senza motore. Chi non usa il C++ passa dalla libreria `OnlineForAll.dll` e dalla sua interfaccia C, [`ofa_c.h`](../../core/include/ofa/ofa_c.h).

```powershell
.\tools\build.ps1 -Shared
```

La libreria è in `build\release\OnlineForAll.dll` (Windows a 64 bit). Per altri sistemi si compila con CMake su quel sistema (vedi [che cosa è provato](4-SICUREZZA_E_LIMITI.md#che-cosa-è-stato-provato)).

| Linguaggio o motore | Come | Provato |
|---|---|---|
| C++ | il nucleo, direttamente | sì |
| C | `ofa_c.h` | sì |
| C# | `bindings/csharp/OnlineForAll.cs` | sì, su .NET Framework |
| Unity | lo stesso file C# | no, nell'editor di Unity |
| Godot .NET | lo stesso file C# | no, in Godot |
| Godot GDScript, Rust, Python, Lua | dall'interfaccia C | no |

## Unity

1. Copia `OnlineForAll.dll` in `Assets/Plugins/x86_64/` e `OnlineForAll.cs` in `Assets/Scripts/`.
2. Metti questo componente su un oggetto della prima scena:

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
        Application.runInBackground = true;          // altrimenti, cambiando finestra, si cade
        Session = new Session(new Config { GameId = "il-mio-gioco", NearbyFull = 3, NearbyMax = 15 });

        string path = System.IO.Path.Combine(Application.persistentDataPath, "player.key");
        byte[] secret = System.IO.File.Exists(path) ? System.IO.File.ReadAllBytes(path) : null;
        if (secret == null || secret.Length != 16)
        {
            secret = Session.MakeSecret();
            System.IO.File.WriteAllBytes(path, secret);
        }
        myId = Session.PlayerId(secret);
    }

    public void HostGame() { Report(Session.Host(new LobbySettings { Name = "La mia lobby" }, myId, "Anna")); }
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
        OnlineForAll.Event e;                        // anche Unity ha un Event
        while (Session.Poll(out e))
        {
            if (e.Type == OnlineForAll.EventType.Chat) { Debug.Log(e.PlayerName + ": " + e.Text); }
            if (e.Type == OnlineForAll.EventType.MatchStarted) { Debug.Log("Si parte: " + e.Text); }
        }
    }

    void OnApplicationQuit() { if (Session != null) { Session.Dispose(); Session = null; } }
}
```

La partita: con Netcode for GameObjects, Mirror o altro. In `StartMatch` metti indirizzo e porta di quella rete, e ognuno si collega quando riceve `MatchStarted`. Per un gioco semplice bastano `Send` e l'evento `GameMessage`.

## Godot .NET

Stesso file C#; la DLL va accanto all'eseguibile, o nella cartella del progetto quando si prova dall'editor. Si chiama `Update()` e `Poll` in `_Process`.

## Dall'interfaccia C

Quattro regole:

- testi in UTF-8 chiusi da zero;
- `struct_size` va riempito con la dimensione della struttura: così la libreria può crescere senza rompere i programmi vecchi;
- i puntatori dentro un evento valgono fino alla chiamata successiva: copia quello che serve;
- una sessione, un thread.

```c
ofa_config c = { 0 };
c.struct_size = sizeof(c);
c.game_id = "il-mio-gioco";
c.keep_place_ms = 60000;
c.hear_opponents = 1;
ofa_session* s = ofa_create(&c);      /* nullo: nessuna porta libera */

/* ogni fotogramma */
ofa_update(s, ofa_now_ms());
ofa_event e;
while (ofa_poll(s, &e)) { if (e.type == OFA_CHAT) { printf("%s: %s\n", e.player_name, e.text); } }

ofa_destroy(s);
```

Un esempio completo è `tests/test_c_api.c`.

**Che cosa manca in C e C#**, e c'è solo in C++: Quick Match, Party, canali personalizzati e richiamate (filtro dei testi, muri, verifica dell'identità), cambio delle regole della lobby già aperta, attributi degli altri giocatori, strumenti per la partita.
