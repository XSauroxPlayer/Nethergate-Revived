# Nethergate Revived

*[Leggi in italiano](README.it.md)*

[![Support me on Ko-fi](https://ko-fi.com/img/githubbutton_sm.svg)](https://ko-fi.com/xsauroxplayer)

![Talking to Vibius in Shadow Valley Fort, in Italian, in a 1704x1325 window](docs/screenshot.png)

**Nethergate** (Spiderweb Software), the role-playing game of Romans and Celts in Britain, version 1.0.2 for
Windows of 2000, running on Windows 10 and 11, in English or Italian. The game draws everything with GDI in a
640x480 picture, switches the screen to 800x600 when it starts and opens its help with WinHelp, which current
Windows no longer has. This project gives it a new `ddraw.dll`, written from scratch, that keeps the desktop as it
is and shows the game scaled to a window or to the whole screen with Direct3D 11.

The original `Nethergate.exe` is unchanged. The fix is one DLL next to it, a small launcher and a settings file.

## Play

1. Download `Nethergate-Revived.zip` from the [Releases](../../releases) page and unzip it.
2. Run `Nethergate\NethergateRevived.exe` and pick the language.

You don't need to install anything. The game opens in a window as big as the screen allows; Alt+Enter or F11
switch to full screen and back. Saved games go to the `Saves` folder next to the game, preferences to
`Data\Neth.dat`.

## What it fixes

- **No screen mode change.** The game asked to switch the monitor to 800x600; now it never does.
- **A picture you can see.** The 640x480 game screen is scaled to the window or the screen (sharp pixels by
  default), and so are the game's dialogs, the automap, the text boxes and the mouse cursors. Clicks land where
  they should at any size and DPI.
- **Help.** `NETHER.HLP` is converted to HTML when the game folder is built; Help > Index opens it in the browser.
- **Saved games** start in the game's `Saves` folder instead of Documents.
- **CPU.** The game's busy loops no longer keep a core at 100 %.
- **Italian.** A complete translation: menus, dialogs, messages, both campaigns (Romans and Celts) with every
  conversation, the words you can ask people about, the typed answers to riddles, the talk window buttons and
  the help. The pictures with writing (the title screen buttons, the stone Done buttons, the decorated dialog
  titles) stay in English.

## Settings

`nethergate.ini`, next to the game:

| Section | Key | Values (default first) | Effect |
| --- | --- | --- | --- |
| `[Game]` | `Language` | `en`, `it` | the language (the launcher sets it) |
| `[Launcher]` | `Ask` | `1`, `0` | 0 = the launcher starts the game without asking (its "don't ask again" box sets it) |
| `[Display]` | `Mode` | `window`, `fullscreen` | Alt+Enter or F11 switch while playing |
| `[Display]` | `Scale` | `0`, *n* | window size in multiples of 640x480 (e.g. 2 or 2.5); 0 = the biggest that fits |
| `[Display]` | `Filter` | `sharp`, `nearest`, `smooth` | how the picture is scaled |
| `[Display]` | `Fit` | `aspect`, `integer`, `stretch` | keep the shape, whole multiples only, or fill the window |
| `[Display]` | `Renderer` | `d3d11`, `gdi` | gdi for PCs without Direct3D 11 (slower) |
| `[Display]` | `Cursor` | `scaled`, `original` | the game's cursors grow with the picture, or not |
| `[Debug]` | `Log` | `1`, `0`, `2` | `nethergate_log.txt`: 0 none, 1 setup and problems, 2 everything |

`NethergateRevived.exe [--lang en|it] [--ask] [game arguments...]`: `--lang` starts a language without the
window, `--ask` shows the window even when `Ask=0`. Other arguments go to the game. `Nethergate.exe` alone works
too, in the language of the ini.

## Building

Needs Python 3 with `pefile`, 7-Zip and Visual Studio 2022 with C++. The game is not in this repository:
put Spiderweb Software's Windows installer of the full game,
[`NethFullWinInstaller.exe`](http://www.spiderwebsoftware.com/ftp/installers/win/NethFullWinInstaller.exe), in
`source\`.

```
powershell -ExecutionPolicy Bypass -File tools/make_dist.ps1
```

It runs `build.bat` (`ddraw.dll` and the launcher) and `tools\build.py` (the game folder, unpacked straight from
the installer without running it, plus the HTML help and the translations), then writes `dist\Nethergate\` and
`dist\Nethergate-Revived.zip`. `python tools\build.py --force` alone rebuilds `game\` for development (saves,
preferences and the ini are kept); `build.bat` then copies the DLL and the launcher into it.

| Path | Contents |
| --- | --- |
| `wrapper\src\` | the `ddraw.dll` sources (C): `main.c` (hooks, saved games folder), `display.c` (virtual screen, windows, mouse), `gpu.c` (Direct3D 11), `help.c` (WinHelp to HTML), `lang.c` (translations) |
| `wrapper\nethergate.ini` | the default settings |
| `launcher\` | `NethergateRevived.exe`, the language choice |
| `lang\it\` | the Italian translation (`key<TAB>text` files, the help pages, talk keys, riddle answers, glossary) |
| `tools\` | `build.py`, `make_dist.ps1`, `lang.py` (extract, check and build translations), `hlp2html.py` (WinHelp to HTML), `unpack_sf4.py` and `blast.py` (Setup Factory 4 installers), `run_test.ps1` (automated test runs), `peek_creatures.ps1` / `move_party.ps1` (test helpers), `disasm.py`, `ghidra\` |
| `NOTES.md` | how the game and the port work, and the findings behind each fix |

### Translating

`python -I tools/lang.py extract` writes every English text to `scratch\lang\en\<block>.tsv` (key = the first 10
hex digits of the SHA-1 of the English text). Translations go to `lang\<code>\<block>.tsv` as `key<TAB>text`;
`lang.py check` reports coverage and errors, `lang.py keys` the conversation keywords that no longer light up, and
`lang.py build` (also run by `tools\build.py`) writes `Data\<code>\`, `lang\<code>.lng` and `help\<code>\`. The
launcher offers every language whose `.lng` file is present. Details in `NOTES.md`.

## Testing

`tools\run_test.ps1` starts the game in a window, performs actions at given seconds (posted clicks, typing, dialog
commands: the real mouse and keyboard are not touched), takes window captures into `logs\`, closes it and prints
what happened:

```
powershell -File tools/run_test.ps1 -Seconds 40 -Shots "30 39" -FrameShots 2 -Actions "11:dclick 294 183;14:vclick 243 303"
```

Environment variables read by `ddraw.dll`:

| Variable | Effect |
| --- | --- |
| `NETHERGATE_LOG_LEVEL=n` | log level, overrides `[Debug] Log` |
| `NETHERGATE_SHOTS=n` | save the shown picture every n seconds in `shots\` (BMP) |

## License

The code in this repository is under the [MIT License](LICENSE). Nethergate and its data belong to their rights
holders.

## Support

This project is free. If it is useful to you, you can [buy me a coffee on Ko-fi](https://ko-fi.com/xsauroxplayer).
