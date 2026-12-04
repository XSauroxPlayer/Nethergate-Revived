# Nethergate Revived

*[Read in English](README.md)*

[![Support me on Ko-fi](https://ko-fi.com/img/githubbutton_sm.svg)](https://ko-fi.com/xsauroxplayer)

![Dialogo con Vibius nel Forte della Valle dell'Ombra, in italiano, in una finestra di 1704x1325](docs/screenshot.png)

**Nethergate** (Spiderweb Software), il gioco di ruolo di Romani e Celti in Britannia, versione 1.0.2 per Windows
del 2000, su Windows 10 e 11, in inglese o in italiano. Il gioco disegna tutto con GDI in un'immagine di 640x480,
all'avvio porta lo schermo a 800x600 e apre l'aiuto con WinHelp, che Windows non ha più. Questo progetto gli dà un
nuovo `ddraw.dll`, scritto da zero, che lascia il desktop com'è e mostra il gioco ingrandito in una finestra o a
schermo intero con Direct3D 11.

Il `Nethergate.exe` originale non è modificato. La correzione è una DLL accanto a lui, un piccolo launcher e un
file di impostazioni.

## Giocare

1. Scarica `Nethergate-Revived.zip` dalla pagina [Releases](../../releases) ed estrailo.
2. Avvia `Nethergate\NethergateRevived.exe` e scegli la lingua.

Non serve installare niente. Il gioco si apre in una finestra grande quanto lo schermo permette; Alt+Invio o F11
passano allo schermo intero e ritorno. Le partite salvate vanno nella cartella `Saves` accanto al gioco, le
preferenze in `Data\Neth.dat`.

## Cosa corregge

- **Nessun cambio di risoluzione.** Il gioco chiedeva di portare il monitor a 800x600; ora non lo fa mai.
- **Un'immagine che si vede.** Lo schermo di gioco di 640x480 è ingrandito alla finestra o allo schermo (pixel
  nitidi di default), e con lui le finestre di dialogo del gioco, la mappa, le caselle di testo e i puntatori del
  mouse. I clic arrivano dove devono a qualunque grandezza e DPI.
- **Aiuto.** `NETHER.HLP` viene convertito in HTML quando si costruisce la cartella del gioco; Aiuto > Indice lo
  apre nel browser.
- **Partite salvate**: le finestre di salvataggio partono dalla cartella `Saves` del gioco invece che da Documenti.
- **CPU.** I cicli di attesa del gioco non tengono più un core al 100 %.
- **Italiano.** Una traduzione completa: menu, finestre, messaggi, le due campagne (Romani e Celti) con tutti i
  dialoghi, le parole su cui si può interrogare la gente, le risposte scritte agli indovinelli, i pulsanti della
  finestra di dialogo e l'aiuto. Le immagini con scritte (i pulsanti della schermata iniziale, i pulsanti di
  pietra Done, i titoli decorati delle finestre) restano in inglese.

## Impostazioni

`nethergate.ini`, accanto al gioco:

| Sezione | Chiave | Valori (il primo è il default) | Effetto |
| --- | --- | --- | --- |
| `[Game]` | `Language` | `en`, `it` | la lingua (la imposta il launcher) |
| `[Launcher]` | `Ask` | `1`, `0` | 0 = il launcher avvia il gioco senza chiedere (lo imposta la casella "Non chiedere più") |
| `[Display]` | `Mode` | `window`, `fullscreen` | Alt+Invio o F11 cambiano durante il gioco |
| `[Display]` | `Scale` | `0`, *n* | grandezza della finestra in multipli di 640x480 (es. 2 o 2.5); 0 = la più grande che ci sta |
| `[Display]` | `Filter` | `sharp`, `nearest`, `smooth` | come viene ingrandita l'immagine |
| `[Display]` | `Fit` | `aspect`, `integer`, `stretch` | mantiene le proporzioni, solo multipli interi, o riempie la finestra |
| `[Display]` | `Renderer` | `d3d11`, `gdi` | gdi per i PC senza Direct3D 11 (più lento) |
| `[Display]` | `Cursor` | `scaled`, `original` | i puntatori del gioco crescono con l'immagine, o no |
| `[Debug]` | `Log` | `1`, `0`, `2` | `nethergate_log.txt`: 0 niente, 1 avvio e problemi, 2 tutto |

`NethergateRevived.exe [--lang en|it] [--ask] [argomenti del gioco...]`: `--lang` avvia una lingua senza la
finestra, `--ask` mostra la finestra anche con `Ask=0`. Gli altri argomenti vanno al gioco. Anche `Nethergate.exe`
da solo funziona, nella lingua dell'ini.

## Compilare

Servono Python 3 con `pefile`, 7-Zip e Visual Studio 2022 con il C++. Il gioco non è in questo repository: metti
in `source\` l'installer Windows del gioco completo di Spiderweb Software,
[`NethFullWinInstaller.exe`](http://www.spiderwebsoftware.com/ftp/installers/win/NethFullWinInstaller.exe).

```
powershell -ExecutionPolicy Bypass -File tools/make_dist.ps1
```

Esegue `build.bat` (`ddraw.dll` e il launcher) e `tools\build.py` (la cartella del gioco, estratta direttamente
dall'installer senza eseguirlo, più l'aiuto HTML e le traduzioni), poi scrive `dist\Nethergate\` e
`dist\Nethergate-Revived.zip`. `python tools\build.py --force` da solo ricostruisce `game\` per lo sviluppo
(salvataggi, preferenze e ini restano); `build.bat` poi ci copia la DLL e il launcher.

| Percorso | Contenuto |
| --- | --- |
| `wrapper\src\` | i sorgenti di `ddraw.dll` (C): `main.c` (agganci, cartella dei salvataggi), `display.c` (schermo virtuale, finestre, mouse), `gpu.c` (Direct3D 11), `help.c` (da WinHelp a HTML), `lang.c` (traduzioni) |
| `wrapper\nethergate.ini` | le impostazioni di default |
| `launcher\` | `NethergateRevived.exe`, la scelta della lingua |
| `lang\it\` | la traduzione italiana (file `chiave<TAB>testo`, le pagine dell'aiuto, le parole chiave dei dialoghi, le risposte agli indovinelli, il glossario) |
| `tools\` | `build.py`, `make_dist.ps1`, `lang.py` (estrae, controlla e costruisce le traduzioni), `hlp2html.py` (da WinHelp a HTML), `unpack_sf4.py` e `blast.py` (installer Setup Factory 4), `run_test.ps1` (prove automatiche), `peek_creatures.ps1` / `move_party.ps1` (aiuti per le prove), `disasm.py`, `ghidra\` |
| `NOTES.md` | come funzionano il gioco e il port, e le scoperte dietro ogni correzione (in inglese) |

### Tradurre

`python -I tools/lang.py extract` scrive ogni testo inglese in `scratch\lang\en\<blocco>.tsv` (chiave = le prime 10
cifre esadecimali dello SHA-1 del testo inglese). Le traduzioni vanno in `lang\<codice>\<blocco>.tsv` come
`chiave<TAB>testo`; `lang.py check` riporta copertura ed errori, `lang.py keys` le parole chiave dei dialoghi che
non si illuminano più, e `lang.py build` (eseguito anche da `tools\build.py`) scrive `Data\<codice>\`,
`lang\<codice>.lng` e `help\<codice>\`. Il launcher offre ogni lingua di cui c'è il file `.lng`. Dettagli in
`NOTES.md`.

## Prove

`tools\run_test.ps1` avvia il gioco in una finestra, esegue azioni ai secondi indicati (clic inviati come messaggi,
testo, comandi alle finestre di dialogo: mouse e tastiera veri non vengono toccati), cattura le finestre in
`logs\`, lo chiude e stampa cosa è successo:

```
powershell -File tools/run_test.ps1 -Seconds 40 -Shots "30 39" -FrameShots 2 -Actions "11:dclick 294 183;14:vclick 243 303"
```

Variabili d'ambiente lette da `ddraw.dll`:

| Variabile | Effetto |
| --- | --- |
| `NETHERGATE_LOG_LEVEL=n` | livello del log, al posto di `[Debug] Log` |
| `NETHERGATE_SHOTS=n` | salva l'immagine mostrata ogni n secondi in `shots\` (BMP) |

## Licenza

Il codice di questo repository è sotto [licenza MIT](LICENSE). Nethergate e i suoi dati appartengono ai rispettivi
titolari dei diritti.

## Supporto

Questo progetto è gratuito. Se ti è utile, puoi [offrirmi un caffè su Ko-fi](https://ko-fi.com/xsauroxplayer).
