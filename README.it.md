# OnlineForAll

**Il gioco online per qualsiasi gioco.** Lobby, partita rapida, chat, chat di prossimità, voce, riconnessione e strumenti per una partita corretta, in C++ puro che non dipende da nessun motore. C'è un plugin pronto per Unreal Engine, un file C# per Unity e Godot, e un'interfaccia C per tutto il resto.

[Read in English](README.md)

> Versione 0.1.0. Supera le sue prove su Windows e Linux, su reti cattive simulate e tra programmi sullo stesso computer. **Non** è ancora stato provato tra computer diversi né su internet: vedi [che cosa è stato provato](docs/it/4-SICUREZZA_E_LIMITI.md#che-cosa-è-stato-provato).

## Che cosa fa

| | |
|---|---|
| **Lobby** | fino a 64 giocatori, squadre, pronti, bot, password, codice di sei caratteri, attributi liberi, espulsione, blocco, votazione |
| **Trovare le persone** | elenco delle lobby della rete locale, pulsante "Gioca" che ne trova una o la apre, gruppo di amici |
| **Chat** | tutti, squadra, amici, vicini, privata; frasi pronte, comandi, filtri, silenziare, segnalare |
| **Chat di prossimità** | sussurro, normale, grido; volume secondo la distanza, muri, telecamere e droni, chi è eliminato non parla con chi gioca |
| **Voce** | sugli stessi canali, solo a chi può sentirla; in Unreal microfono e audio sono già collegati |
| **Se cade la rete** | si rientra da soli, con posto, squadra e attributi; a scelta, la lobby passa a un altro host |
| **Per la partita** | compensazione del ritardo, controllo delle richieste impossibili, invio solo di ciò che è vicino, liste mandate per differenze, squadre pari |
| **Per provare** | una rete finta con ritardi, perdite e interruzioni, ripetibile |

Pesa poco: il nucleo è di circa 5.000 righe senza dipendenze, e non serve nessun server.

## Che cosa non fa

Non replica la partita (lo fa il motore), non cifra, e non attraversa i router di casa: per giocare su internet serve una porta aperta, oppure un adattatore per Steam o EOS che **non è incluso** ma ha il suo posto pronto. È tutto in [Sicurezza e limiti](docs/it/4-SICUREZZA_E_LIMITI.md).

## Si comincia

**Unreal 5.7**

```powershell
.\tools\package_unreal.ps1 -To C:\IlMioGioco\Plugins
```

**Unity, Godot .NET, C#** (e il programma di esempio)

```powershell
.\tools\build.ps1 -Shared
```

**Provalo subito**, in due terminali:

```powershell
.\build\release\ofa_console.exe host Anna
```
```powershell
.\build\release\ofa_console.exe join Bruno
```

**C++**: un programma completo è nei [primi dieci minuti](docs/it/1-GUIDA.md#2-i-primi-dieci-minuti) della guida.

## Documentazione

1. [Guida](docs/it/1-GUIDA.md): dai primi dieci minuti a ogni funzione, eventi, errori
2. [Unreal](docs/it/2-UNREAL.md): Blueprint e C++
3. [Unity, Godot e altri motori](docs/it/3-ALTRI_MOTORI.md)
4. [Sicurezza e limiti](docs/it/4-SICUREZZA_E_LIMITI.md): prima di pubblicare
5. [Lavorare su OnlineForAll](docs/it/5-SVILUPPO.md): com'è fatto, le prove, come aggiungere cose

## Cartelle

```
core/       il nucleo: include/ofa (quello che si usa) e src
unreal/     il plugin, e un progetto vuoto per provarlo
bindings/   C#
examples/   una lobby con chat in un terminale
tests/      prove automatiche
tools/      compilare, controllare, preparare
docs/       guide, in italiano e in inglese
```

## Licenza

[MIT](LICENSE): si può usare in qualsiasi gioco, anche a pagamento. L'unica condizione è conservare la nota di copyright e il testo della licenza insieme al codice o al gioco che lo contiene. Per esempio nei titoli di coda o nel file delle licenze di terzi:

> OnlineForAll, Copyright (c) 2026 Hhapca, licenza MIT

Le modifiche a questo repository sono approvate dal proprietario: vedi [come proporne una](CONTRIBUTING.md).
