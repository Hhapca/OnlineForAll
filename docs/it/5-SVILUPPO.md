# Lavorare su OnlineForAll

## Com'è fatto

```
          il gioco
  Unreal (subsystem) · C# · C · C++
-------------------------------------------
  Session      lobby, chat, voce, messaggi        Party, QuickMatch
  ChatRules    chi sente chi                      LagCompensator, ActionGuard...
-------------------------------------------
  NetHost      connessioni, ordine, conferme, limiti
-------------------------------------------
  IDatagramSocket    UDP · SimNetwork · (Steam, EOS)
  IDirectory         rete locale · (Steam, EOS, web)
```

Ogni strato conosce solo quello sotto. `NetHost` non sa che cos'è una lobby; `Session` non sa che cos'è un motore. **Nel nucleo non entra mai niente di un gioco o di un motore.**

- **Collegarsi.** Il client chiede; l'host risponde con un biscotto calcolato dall'indirizzo, senza ricordare niente; il client lo rimanda; solo allora esiste una connessione, con un gettone a 64 bit.
- **Messaggi garantiti.** Divisi in pezzi da 1024 byte, numerati, finestra di 64, rimandati finché non sono confermati.
- **Stato della lobby.** L'host manda una fotografia completa quando cambia qualcosa; il client la confronta con la sua e ne ricava gli eventi. Non ci sono "piccoli aggiornamenti" che possano divergere.
- **Dati dalla rete.** Si leggono con `ByteReader`, che non va mai oltre la fine, e si usano solo se `Done()`.

## Compilare e provare

Serve Visual Studio 2022 con il C++ (vanno bene anche i soli Build Tools).

| Comando | Che cosa fa |
|---|---|
| `.\tools\build.ps1 -Test` | nucleo, esempio, prove |
| `.\tools\build.ps1 -Asan -Test` | lo stesso, con il controllo degli errori di memoria |
| `.\tools\build.ps1 -Test -Only Chat_` | solo le prove con quel nome |
| `.\tools\build.ps1 -Shared` | anche `OnlineForAll.dll` |
| `.\tools\test_csharp.ps1` | il C# contro la DLL |
| `.\tools\check_docs.ps1` | compila gli esempi delle guide |
| `.\tools\test_unreal.ps1` | plugin in un progetto vuoto, partita tra due copie |

`test_unreal.ps1` ha bisogno di circa 2,5 GB di memoria liberi. Se Unreal non è nella cartella solita, imposta `OFA_UE_ROOT`.

A ogni invio su GitHub, `.github/workflows/check.yml` ripete le prove su Windows e su Linux.

## Aggiungere una prova

Una prova è una funzione. `World` mette più giocatori su una rete finta:

```cpp
#include "../../tests/test.h"

TEST(Chat_TeamStaysInTheTeam)
{
	World w(7);                                  // stesso seme, stessa storia
	w.Net.Conditions.loss = 0.1;
	CHECK(w.Fill(3));                            // tre giocatori in una lobby
	w.S[1]->SendChat(ofa::channels::Team, "ciao");
	w.Run(1000);
	CHECK(w.Count(2, ofa::EventType::Chat) == 0); // il 2 è nell'altra squadra
}
```

## Regole

- C++17, niente eccezioni, niente RTTI, niente librerie esterne, nessun avviso (`/W4 /WX`).
- Un errore trovato diventa prima una prova che fallisce, poi una correzione.
- I numeri di `Error`, dei canali e dei messaggi viaggiano in rete: si aggiungono in fondo, non si spostano mai.
- Se cambia il formato dei pacchetti, si alza `ProtocolVersion` in `net_host.cpp`.
- Nelle strutture di `ofa_c.h` i campi nuovi vanno in fondo.
- Una funzione nuova si scrive anche nelle guide, in tutte e due le lingue.

## Prossimi passi possibili

In ordine di utilità: prove tra computer diversi; adattatore EOS o Steam (internet senza aprire porte, identità vere, traffico cifrato); prova con un server dedicato; Quick Match e strumenti di partita anche in C e C#.
