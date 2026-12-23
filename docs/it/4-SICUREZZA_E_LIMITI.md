# Sicurezza e limiti

Da leggere prima di pubblicare un gioco.

## Che cosa protegge

- **Pacchetti rovinati o inventati** non fanno cadere il programma: ogni dato è controllato prima dell'uso, e le prove ne mandano a migliaia con il controllo degli errori di memoria acceso.
- **Chi inonda** di pacchetti viene limitato e poi disconnesso.
- **Indirizzi falsi**: una connessione parte solo dopo aver dimostrato che l'indirizzo è vero. Le risposte alle ricerche non sono mai più grandi delle domande, quindi non servono ad attaccare altri.
- **La password della lobby** non viaggia: si dimostra di conoscerla.
- **Il posto di chi è caduto** è protetto da un gettone casuale.
- **La chat che non ti spetta non ti arriva.** Decide l'host.
- **Chi non è l'host** non può cambiare squadre altrui, espellere, iniziare o finire la partita.

## Che cosa NON protegge

**Il traffico non è cifrato.** Chi controlla la rete (un Wi-Fi pubblico, per esempio) può leggere chat, voce e il gettone di riconnessione, e chi sa manipolare i pacchetti può prendere il posto di un altro. Non mandare mai password di account, dati personali o pagamenti. Se serve la cifratura, si aggiunge sotto, con un `IDatagramSocket` (le reti di Steam ed EOS cifrano già). La password data a `Party::Bring` è leggibile.

**L'host può barare.** Il computer di chi ospita conosce tutto e decide tutto. Va bene tra amici; per classifiche o tornei serve un server tuo.

**L'identità sulla rete locale è una parola data.** Senza `verifyIdentity`, un programma truccato può dichiarare il numero di un altro, e chi è stato espulso può tornare con un numero nuovo da un altro indirizzo.

**L'host vede l'indirizzo di rete** di chi entra, e chi entra vede quello dell'host. Con la migrazione dell'host tutti vedono quelli di tutti.

**Gli attributi di una lobby pubblica** sono visibili a chiunque nella rete.

**Non è un antitrucco.** `ActionGuard` e la compensazione del ritardo aiutano il server a non credere all'impossibile; non trovano chi mira con un programma.

La chat tra persone comporta anche doveri: segnalazioni, silenziamento, età minima, regole della piattaforma. Gli strumenti ci sono (`Mute`, `Report`, `textFilter`); le regole le decidi tu.

## Che cosa non è incluso

- Gioco su internet **senza aprire porte** sul router: servono Steam, EOS o un server di passaggio. C'è il punto dove collegarli, non l'adattatore.
- Ricerca di lobby su internet.
- Account, elenco amici della piattaforma, classifiche, progressi, acquisti.
- Replica della partita: la fa il motore.
- Passaggio della **partita** a un altro host.
- Voce fuori da Unreal: si trasporta, ma microfono e audio vanno collegati.
- IPv6 e versioni per il browser.

## Che cosa è stato provato

| | |
|---|---|
| 34 prove automatiche del nucleo su Windows, anche con il controllo degli errori di memoria | sì |
| reti simulate con ritardi, perdite, doppioni e interruzioni | sì |
| due programmi sullo stesso computer, con socket veri | sì |
| interfaccia C e C# con la DLL | sì |
| plugin in un progetto Unreal 5.7 vuoto: partita tra due copie sullo stesso computer | sì |
| due computer diversi, Wi-Fi, internet | **no** |
| microfono e altoparlanti | **no** |
| editor di Unity e Godot | **no** |
| macOS, console, telefoni | **no** |
| Linux e `CMakeLists.txt` (nucleo) | sì, sui computer di GitHub |
| gioco Unreal impacchettato, senza editor | **no** |
| server dedicato di Unreal | **no** |

È la versione 0.1.0: la prima. Prima di un'uscita vera va provata tra computer diversi e con persone vere.
