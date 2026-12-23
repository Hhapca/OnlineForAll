# OnlineForAll in Unreal

Plugin per Unreal Engine 5.7, usabile da Blueprint e da C++. Non dipende da nessun gioco: viene provato in un progetto vuoto (`unreal/TestProject`).

**Come si divide il lavoro.** OnlineForAll trova le persone, le tiene insieme, le porta nella partita e fa parlare. La partita (movimento, colpi, punteggio) usa la **replica normale di Unreal**: se il tuo gioco non replica già le sue cose, il plugin non lo fa al posto tuo.

## 1. Installazione

1. Prepara il plugin (unisce il nucleo e la parte Unreal):

   ```powershell
   .\tools\package_unreal.ps1 -To C:\IlMioGioco\Plugins
   ```

2. Rigenera i file del progetto e compila. Serve un progetto con C++: se è solo Blueprint, aggiungi una classe C++ qualsiasi dall'editor.
3. Se usi il C++, aggiungi `"OnlineForAll"` ai moduli nel tuo `.Build.cs`.
4. Apri **Project Settings > Plugins > OnlineForAll** e scegli almeno **Game Id** e **Lobby Map**.

Per aggiornarlo rilancia lo stesso comando. Se hai modificato il plugin dentro il gioco, quelle modifiche vengono sostituite: falle nel repository.

## 2. Una lobby in cinque minuti (Blueprint)

Tutto passa da **Get Game Instance Subsystem → OnlineForAll Subsystem**. Vive quanto il gioco, quindi lobby e chat restano da una mappa all'altra.

1. Nel menu, all'inizio: **Set Player Name**, poi collega gli eventi **On Joined**, **On Join Failed**, **On Players Changed**, **On Chat**.
2. Pulsante *Gioca*: **Quick Match**, con le impostazioni della lobby da aprire se non ne trova una.
   Pulsante *Crea*: **Host Lobby**. Pulsante *Codice*: **Join By Code**.
3. *On Players Changed*: svuota la lista e rifalla con **Get Players** (nome, squadra, pronto, ping).
4. Casella di testo, quando si preme Invio: **Send Chat Line**. *On Chat*: aggiungi una riga.
5. Pulsante *Pronto*: **Set Ready**. Pulsante *Via*, solo se **Is Host**: **Start Match**.

In **Map** scrivi il nome della mappa come per Open Level: `/Game/Maps/Porto`.

### Lo stesso in C++

```c++
#include "OnlineForAllSubsystem.h"

UOnlineForAllSubsystem* Online = GetGameInstance()->GetSubsystem<UOnlineForAllSubsystem>();
Online->SetPlayerName(TEXT("Anna"));
Online->OnJoined.AddDynamic(this, &UMyMenu::HandleJoined);     // funzioni con UFUNCTION()
Online->OnChat.AddDynamic(this, &UMyMenu::HandleChat);

FOFALobbySettings Lobby;
Lobby.Name = TEXT("Venerdì sera");
Lobby.Map = TEXT("/Game/Maps/Porto");
Lobby.MaxPlayers = 10;
const EOFAError Error = Online->QuickMatch(Lobby);
```

## 3. Che cosa succede con Start Match

1. L'host apre la mappa come server (`?listen`).
2. A ogni giocatore arriva un **biglietto** segreto, valido solo per lui.
3. Tutti vengono portati sul server; il biglietto dice chi sono davvero.
4. Sul server arriva **On Player Entered** con il numero del giocatore: da qui **Get Player Id Of** e **Get Controller Of** funzionano.

Chi non è nella lobby viene respinto (**Only Members**). Chi entra in lobby a partita iniziata viene portato dentro. Con **End Match** tornano tutti alla **Lobby Map**, ancora insieme.

La squadra scelta in lobby si legge sul server, per esempio nel tuo GameMode:

```c++
void AMyGameMode::HandlePlayerEntered(int64 PlayerId)   // collegata a OnPlayerEntered
{
	UOnlineForAllSubsystem* Online = GetGameInstance()->GetSubsystem<UOnlineForAllSubsystem>();
	FOFAPlayer Player;
	if (Online->GetPlayer(PlayerId, Player))
	{
		SpawnInTeam(Online->GetControllerOf(PlayerId), Player.Team);
	}
}
```

Collega l'evento in `InitGame` del GameMode: l'host stesso entra molto presto, e più tardi si perderebbe il suo.

**Fai tu il viaggio?** Togli **Travel** dalle impostazioni: Start Match ed End Match danno solo gli eventi.

Le porte sono due: quella di OnlineForAll (47700 UDP) e quella di Unreal (7777 UDP). Per giocare da internet senza una rete di piattaforma, sul router di chi ospita vanno aperte entrambe.

## 4. Chat e chat di prossimità

**Send Chat** con il canale *All, Team, Group, Nearby, Private*; **Send Quick** per le frasi pronte. Il testo in **On Chat** è già pulito, ma mostralo in un **Text Block**, non in un Rich Text.

Per la chat di prossimità non devi fare niente: durante la partita il plugin legge dal server la posizione dei personaggi. Dalle impostazioni si scelgono distanze di sussurro, voce normale e grido, se gli avversari sentono e quanto passa attraverso i muri (canale Visibility).

Sul server puoi anche dire:

| Funzione | Quando |
|---|---|
| **Set In Play** (giocatore, no) | è stato eliminato: parla solo con gli eliminati, secondo **Life Rule** |
| **Set Chat Open** (sì) | tra un round e l'altro tutti sentono tutti |
| **Set Ear** (giocatore, attore) | ascolta da una telecamera o da un drone; vuoto: di nuovo dal corpo |

## 5. Voce

**Start Talking** (canale, volume) apre il microfono, **Stop Talking** lo chiude: collegali al tasto "premi per parlare". **Is Talking** serve per l'icona accanto al nome. La voce sul canale *Nearby* viene dalla direzione di chi parla.

Usa la registrazione e il codec Opus di Unreal (modulo *Voice*), che il plugin accende da solo. Il microfono non viene mai aperto se non chiami Start Talking.

La codifica è provata in automatico; **microfono e altoparlanti veri vanno provati da te**, con due computer. Usa le cuffie: non c'è la cancellazione dell'eco.

## 6. Compensazione del ritardo

Chi spara vede gli altri dov'erano poco fa. Con **OFA Lag Compensation** (un subsystem del mondo) il server controlla il colpo in quel momento.

```c++
#include "OnlineForAllLagCompensation.h"

// Personaggio, BeginPlay (sui client non fa niente)
GetWorld()->GetSubsystem<UOFALagCompensation>()->Register(this);

// Client che spara: manda anche il momento
ServerShoot(Start, Direction, GetWorld()->GetSubsystem<UOFALagCompensation>()->GetShotTime());

// Server
void AMyCharacter::ServerShoot_Implementation(FVector_NetQuantize Start, FVector_NetQuantizeNormal Direction, double Time)
{
	// 1. la richiesta è possibile? cadenza, munizioni, e Start vicino a dove il server sa che siamo
	// 2. i muri, adesso
	FHitResult Wall;
	const float Range = 10000.f;
	const bool bWall = GetWorld()->LineTraceSingleByObjectType(Wall, Start, Start + Direction * Range, ECC_WorldStatic);
	// 3. le persone, com'erano
	for (const FOFARewindHit& Hit : GetWorld()->GetSubsystem<UOFALagCompensation>()->ConfirmShot(Time, Start, Direction, bWall ? Wall.Distance : Range, this))
	{
		UGameplayStatics::ApplyDamage(Hit.Actor, Hit.Bone == TEXT("head") ? 100.f : 30.f, GetController(), this, nullptr);
		break; // il primo è il più vicino
	}
}
```

Le parti del corpo sono quelle del **Physics Asset** della mesh, con il nome dell'osso. Senza Physics Asset si usa la capsula. Su un server senza schermo, metti la mesh su **Always Tick Pose and Refresh Bones**, altrimenti le ossa restano ferme.

`Max Rewind Seconds` (0,25) limita il vantaggio di chi ha una connessione lenta.

## 7. Messaggi fuori dalla partita

In lobby non c'è ancora la replica di Unreal. Per votare la mappa o scegliere un personaggio: **Set Attribute** (lo vedono tutti, resta) oppure **Send Game Message** e **On Game Message** (byte a tua scelta, canali 0-199).

## 8. Provare da soli

Avvia due copie del gioco sullo stesso computer, fuori dall'editor:

```powershell
& "C:\Program Files\Epic Games\UE_5.7\Engine\Binaries\Win64\UnrealEditor.exe" "C:\IlMioGioco\IlMioGioco.uproject" -game -windowed -ResX=960 -ResY=540
```

Nelle versioni di sviluppo la seconda copia riceve un'identità diversa da sola. Nella versione Shipping no: due copie sullo stesso computer sono la stessa persona.

La prova automatica del plugin compila il progetto vuoto e fa giocare due copie: ricerca, lobby, partita, chat di prossimità, colpo compensato, connessione tagliata e ritorno, fine partita.

```powershell
.\tools\test_unreal.ps1
```

## 9. Impostazioni

| Voce | Predefinito | |
|---|---|---|
| Game Id | nome del progetto | giochi diversi non si vedono |
| Game Version | 1 | alzala quando due versioni non possono giocare insieme |
| Port | 47700 | questa o una delle 7 successive |
| Timeout Seconds | 30 | più del tuo caricamento più lungo |
| Keep Place Seconds | 90 | posto tenuto a chi è caduto |
| Host Migration | no | la lobby continua se l'host se ne va; la partita no |
| Travel | sì | Start/End Match cambiano anche mappa |
| Lobby Map | mappa predefinita | dove si torna |
| Only Members | sì | sul server entrano solo quelli della lobby |
| Chat, Nearby chat, Voice | | vedi sopra |

Ogni funzione risponde con un **EOFAError**; il significato è nella [tabella degli errori](1-GUIDA.md#17-tutti-gli-errori).

## 10. Server dedicato

Il plugin non ha bisogno di schermo, ma il motore scaricato dal Launcher **non può compilare** un server dedicato: serve il sorgente di Unreal da GitHub. Il server apre la lobby con Host Lobby e occupa un posto come gli altri membri. Non è stato provato.

## 11. Quando qualcosa non va

**`the core is missing` durante la compilazione.** Hai copiato `unreal/OnlineForAll` a mano: usa `package_unreal.ps1`.

**"The map did not open as a server".** Il nome in *Map* è sbagliato, oppure la mappa non è nel pacchetto (Project Settings > Packaging > List of maps).

**Tutti in lobby, ma la partita non si apre.** Il firewall dell'host blocca la porta 7777.

**L'host non riceve On Player Entered per sé.** L'evento è stato collegato troppo tardi: vedi [3](#3-che-cosa-succede-con-start-match).

**La compilazione finisce la memoria.** Aggiungi `-MaxParallelActions=2 -NoUBA` a `Build.bat`, come fa `test_unreal.ps1`.

## 12. Oltre il subsystem

`Online->GetSession()` dà la sessione del nucleo, con tutto quello che c'è nella [guida](1-GUIDA.md). Non chiamare `Update` né `PollEvent`: lo fa già il plugin. I canali 200-255 dei messaggi sono riservati.
