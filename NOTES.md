# Nethergate (Spiderweb Software, 1998-2000) on Windows 11: notes

Goal: the original Nethergate (not *Resurrection*) runs on Windows 10/11 from a folder, no installer, no CD,
scaled to any resolution. Route: our own `ddraw.dll` next to the unchanged `Nethergate.exe` (same family as
Rats!, Battle Pets, Blip & Blop).

## Material

| Path | Contents |
| --- | --- |
| `source/NethFullWinInstaller.exe` | the full game v1.0.2 for Windows, the installer Spiderweb Software serves at http://www.spiderwebsoftware.com/ftp/installers/win/NethFullWinInstaller.exe (sent by them on request, 2026-12-03), MD5 a1bf3b905489e92d0792a74bebf87de1. **The source of the port** (since 2026-12-04). |
| `source/NethFullv103Installer.zip` | the Mac v1.0.3 (http://www.spiderwebsoftware.com/ftp/installers/mac/NethFullv103Installer.zip), not used |
| `source/Nethergate (USA).zip` | redump of the US retail CD, v1.0.1 (archive.org item `nethergate-usa`, http://redump.org/disc/107211/), 65,399,906 bytes: `.bin` (raw 2352-byte sectors, Mode 1) + `.cue`. The first base of the port, now only for comparison. |
| `extracted_cd/` | files read from the CD image: `INSTALL.EXE` (the full game), readme, licence, autorun |
| `extracted_cd/full/` | `INSTALL.EXE` unpacked by `tools/unpack_sf4.py` (219 files) |
| `scratch/sw_win/` | `NethFullWinInstaller.exe` unpacked (219 files) |
| `scratch/ng102/` | the shareware 1.0.2 (June 2000), for comparison only |
| `decomp/sw102/`, `decomp/cd/`, `decomp/ng102/` | Ghidra exports (`all.c`, `functions.tsv`, `strings.tsv`) of the full 1.0.2, CD and shareware 1.0.2 exes; `decomp/sw102_Nethergate.exe` and `decomp/cd_Nethergate.exe` are the exes |
| `ghidra_project/` | Ghidra project `Nethergate` |

## The Spiderweb installer (v1.0.2)

- Setup Factory 4 like the CD's `INSTALL.EXE` (below), 219 files, the same set: the demo 1.0.2 exe build made
  registered, the full `Roman.dat`, `Celt.dat`, `Shared.dat`, `Weap.dat` and the graphics G1532-1535.
- The scenario texts are those of the CD except a few (178 units new or changed, all translated); the help file is
  rewritten with typographic apostrophes and quotes (in a separate font, "Times New Roman Baltic") and a newer order
  form.

## The CD (v1.0.1)

- ISO 9660, label `NETHERGATE`. Root: `INSTALL.EXE` (6,139,343 bytes, MD5 ae7ce6cb439283d0c55de63757b8877c) = the
  full game; `NETHERGA/NETHDEMO/INSTALL.EXE` = the demo; `DEMOS/` = demos of Exile 1-3 and Blades of Exile;
  `AUTORUN.EXE`, `DATA/MENU*` (autorun menu), `OTHERSTU/` (screenshots).
- `INSTALL.EXE` is Setup Factory 4 (as the 1.0.2 demo): after the PE, magic `E0..E6`, a count, the setup files
  (PKWare DCL "blast" compressed: `irsetup.dat` holds the file list with paths, sizes and CRC-32s), then the
  game files, each blast-compressed. `tools/unpack_sf4.py` unpacks it, CRCs checked.
- Installed files: `Nethergate.exe`, `NETHER.HLP` (WinHelp), `README.TXT`, `License.txt`, `ORDERFRM.TXT`,
  `nether.ico`, `Data/` (scenario data `Roman.dat`, `Celt.dat`, `Shared.dat`, `Outdoor.dat`, `Weap.dat`, graphics
  `G*.bmp`, sounds). Nothing goes to the registry or Windows folders.

## The exe

| | full 1.0.2 (the port) | CD 1.0.1 | shareware 1.0.2 |
| --- | --- | --- | --- |
| size | 8,384,512 | 4,676,096 | 8,384,512 (bigger resources) |
| PE time stamp | 0x394f8e3b (20 Jun 2000) | 0x38789e8f (Jan 2000) | 0x393fcc5e (8 Jun 2000) |
| MD5 | 2990d091b7646767e078635dac94ca8d | 8c6b3766d0c0f44598d2a376150aad5a | |
| version resource | 1, 0, 0, 0 | 1, 0, 0, 0 | 1, 0, 0, 0 |

Addresses below are of the full 1.0.2 where they say so; the older sections give the CD's. Code from about
0x41c000 on is 0x70-0x90 higher in 1.0.2 (talk window +0x90, riddles +0x90..+0x94); `.data` is the same up to
about 0x4ad470 and +2 after it (party position copy 0x4ad482 -> 0x4ad484); the creature table 0x47cc60 and the talk
button table 0x4cd000 do not move.

Image base 0x400000, no relocations stripped, no ASLR flags. Imports: DDRAW (`DirectDrawCreate` only), GDI32,
USER32 (incl. `WinHelpA`, `CreateDialogParamA`, `DialogBoxParamA`), WINMM (`PlaySoundA`), comdlg32 (open/save
dialogs), KERNEL32. No registry, no profile APIs, no CD check.

## Registration: the CD and the full 1.0.2 are the full game (confirmed)

Full 1.0.2: the byte is `DAT_004d5918`, in `.data` with the value 1, read by the town load (`FUN_0041c770`) and the
Shareware Demon node; no dialog 821/822 calls. The rest of this section is about the CD.


- The shareware lock is one byte, compiled in. CD exe: `DAT_004d5908`, demo: `DAT_004ca2bb`. Both builds read it
  in exactly two places and never write it (a byte scan for the address finds only these two `cmp`):
  - `FUN_0041c700` (town load, CD): `if (param_1 < 2 && !registered)` fills the 48x48 town
    map with terrain 0x38, i.e. the locked areas;
  - `FUN_0044d590` (special nodes, CD): case 4 `if (!registered) { *param_4 = 1; dialog 874 }`,
    dialog 874 = the Shareware Demon ("Suddenly, a horrible creature appears ... click on How To Order").
- CD: the byte is in `.data` (0x4cd000..) with the initial value **1**. Demo: it is in `.bss` (0x460000..,
  zero-filled, no file bytes) = **0**. So the CD build is registered by construction, the demo can never be.
- The demo also calls dialogs 821/822 (character editor: "This feature isn't active in the unregistered
  character editor", "the shareware demon says that you can't save your changes"); the CD exe has no such calls.
- The key-entry dialog (1075, "Enter key here:", text still says *Exile III*) and the dialogs 1074/1076 are
  leftovers from Exile III: no code opens them in either build. Same for 1094 (the other demon text).
- `Data/Weap.dat` (only on the CD) is not a key: `FUN_0041d860` reads it for the "Incompatability in Nethergate
  data" check at scenario load. The demo's version sets that flag without reading a file.
- The scenario data are the same game in both (`Outdoor.dat` identical, the others differ by a few hundred bytes).

## Display (CD exe)

- `FUN_0043d800` (start-up): registers classes `Nethergate` (main, menu resource 1) and
  `Nethergate Dialogs`; `LoadLibraryA("DDRAW.DLL")` + `DirectDrawCreate`; main window = the whole desktop
  (`GetWindowRect(GetDesktopWindow())`), style 0x10cf0000 (overlapped, visible), or 0x90400000 popup when the
  desktop is narrower than 650 or there is no DirectDraw.
- DirectDraw is used only to change the screen mode: `SetCooperativeLevel(hwnd, DDSCL_NORMAL)` (+0x50),
  `SetDisplayMode(800, 600, bpp)` falling back to 640x480 (+0x54), bpp = current desktop bpp
  (`GetDeviceCaps(BITSPIXEL) * PLANES`, `FUN_0043fde0`), `RestoreDisplayMode` (+0x4c) and `Release` at exit.
  Preference `DAT_004d590b`: 0 = always change, 1 = ask (dialog 810: "Nethergate plays best at 800x600 ..."),
  2 = never. No surfaces: **everything is drawn with GDI** (`SetDIBitsToDevice`, `StretchBlt`, compatible DCs).
- Layout (`FUN_0041dbb0`): preference `DAT_004d590e` ("use the whole screen", default 1). Off, or desktop
  narrower than 650: the main window is moved to 648x510 centred (client 640x480); on: the window covers the
  desktop and the 620x420-ish play area is centred at ((w-620)/2, (h-420)/2). Three child `scrollbar` windows
  (text area, item list, ...) are placed in client coordinates.
- Dialogs: the ~119 `RT_DIALOG` resources (converted Mac DLOGs; items are statics whose text codes the item
  type, e.g. `1_63` a button, `5_716` a picture) are only **measured**: `CreateDialogParamA(template, NULL)`,
  invisible; in its WM_INITDIALOG (proc 0x415e70) the game creates the real window, class `Nethergate Dialogs`,
  style 0, sized from the item rects with `GetDialogBaseUnits` and the frame it assumes (content + 4 wide, + 24
  high), centres it on the desktop (`FUN_00418460`) and destroys the template. The game draws these windows
  itself (GetDC). Text input: an `edit` child (0x50800000) in such a window. The automap is a real modeless
  dialog (template 1046 "Nethergate Map", 0x90c80000, OK buttons) owned by the main window, also drawn by the
  game, placed at the bottom left of the main client (`GetClientRect(main)` + `MoveWindow`, proc 0x4585b0).
- The game keeps one DC of the main window for its whole life (`DAT_004a603c`, `FUN_0041dbb0`): nothing would be
  shown if we presented only on ReleaseDC.
- Files: data under `<exe folder>\Data\` (`FUN_0041aca0`), preferences in `Data\Neth.dat` (created at run
  time), saved games where the player picks them (common dialogs, default name `nethergate.sav`). Help:
  `WinHelpA` on `NETHER.HLP` (no WinHelp on Windows 10/11).

## The port (`wrapper/`, our ddraw.dll)

| Problem | Fix |
| --- | --- |
| The game switches the screen to 800x600 (asks first) | `main.c`: our `DirectDrawCreate` fails: the game keeps the screen and never asks. |
| Fixed 640x480 GDI picture, tiny today | `display.c`: a virtual screen of 640x480 (`GetWindowRect(GetDesktopWindow())` returns it, also before the main window exists, so the game picks its windowed layout, offsets 5,5) mapped onto the main window's picture. The main window, the `Nethergate Dialogs` windows and the automap are "managed": each has a memory picture of its client in a file mapping (every `GetDC`/`BeginPaint` gets a fresh DC with its own view of it, so DC states never mix), virtual geometry (`GetWindowRect`, `GetClientRect`, `MoveWindow`, `SetWindowPos`, `ScreenToClient`, `GetCursorPos`) and mouse messages mapped back. Dialog windows are real windows owned by the main window: client = virtual client x scale, placed where their virtual position maps; when the player drags one, its virtual position follows. Controls in managed windows (3 scroll bars, the text box, the map's buttons) are real, moved and sized to their scaled place. |
| Showing the pictures | Main window: Direct3D 11, bitblt-model swap chain (`DXGI_SWAP_EFFECT_DISCARD`: a flip-model one would cover the child scroll bars), sharp / nearest / smooth shader from Rats!. Dialogs: GDI (sharp = whole-multiple StretchBlt, then HALFTONE). Shown when a game DC is released, after WM_PAINT, before every `GetMessageA`, on an empty `PeekMessageA` and every 15 ms from `GetTickCount` busy waits, only when the picture changed (memcmp with the last one shown). |
| DPI | The game's thread stays DPI unaware (its measuring dialogs keep 96 dpi sizes; our window procedures call the game's in the unaware context); our windows are per-monitor aware and scaled by us. |
| Small cursors | `SetCursor`: the game's cursors scaled by the rounded picture scale, crisp (Rats! code). |
| A core at 100 % | an empty `PeekMessageA` waits up to 1 ms for input; `GetTickCount` sleeps 1 ms after 50 calls in the same tick. |
| Text controls in the 96 dpi system font (the game never sets a font) | `display.c` `scale_font`: Edit, Button and Static controls in managed windows get Arial bold, 16 px x scale. |
| Saved games offered in Documents (`nethergate.sav` without a folder) | `main.c`: `GetOpenFileNameA` / `GetSaveFileNameA` start in `<game>\Saves` (created on demand) when the game's file name has no folder; after a pick the game's buffer holds the full path, so the next dialog starts there. |
| No WinHelp on Windows 10/11 | `tools/hlp2html.py` (from Rats!, plus a fallback title: NETHER.HLP has none) converts NETHER.HLP to `help\` at build time (15 topics, 12 pictures); `help.c`: `WinHelpA` opens `help\index.html` (or `context_<n>.html`) in the browser. The game calls only `WinHelpA("nether.hlp", HELP_CONTENTS)` (Help > Index). The CD's .hlp has no apostrophes at all ("youll", "didnt"); the 1.0.2 one writes them in another font, which hlp2html folds into the surrounding text (a font change to a run of only typographic quotes and dashes is ignored, the font carries over paragraphs as in WinHelp), so "couldn't" stays one piece of text. |
| Unknown exe | other PE time stamp: no hooks (DirectDraw still refused). |

Settings: `nethergate.ini` (`[Display]` Mode window/fullscreen, Alt+Enter or F11; Scale; Filter; Fit; Renderer;
Cursor; `[Debug]` Log). Log: `nethergate_log.txt` in the game folder.

## Tools

- `build.bat` (VS 2022 CMake, Win32) -> `wrapper/build/ddraw/Release/ddraw.dll` and
  `wrapper/build/launcher/Release/NethergateRevived.exe`, copied into `game/`.
- Launcher `NethergateRevived.exe` (`launcher/launcher.c`, from the Super Taxi Driver port): asks Italiano/English
  (only languages whose `lang\<code>.lng` is present), writes `[Game] Language` and starts Nethergate.exe; "Non
  chiedere più / Don't ask again" sets `[Launcher] Ask=0`. `--lang it|en` skips the window, `--ask` forces it, other
  arguments go to the game. Nethergate.exe alone still works (language from the ini).
- `python tools/build.py [--installer source/NethFullWinInstaller.exe] [--out game] [--force]`: the game folder
  straight from Spiderweb's installer (checked by MD5), unpacked by `tools/unpack_sf4.py` (CRCs checked),
  `Nethergate.exe` checked by MD5, plus ddraw.dll, the launcher, nethergate.ini, `help\` (hlp2html) and the
  translations (`lang/`). Everything is built in a temporary folder first; only then `--force` copies over every
  file the game or the player added (Neth.dat, Saves, the ini, logs) and replaces the old folder, so a failed build
  (e.g. a translation error) leaves it untouched. (The CD image reader of the first version is gone; the CD build
  is in `scratch/build.py.cd_backup`.)
- `powershell -File tools/run_test.ps1 -Seconds 40 -Shots "30 39" -Actions "11:dclick 294 183;14:vclick 243 303"`:
  runs the game (log level 2), PrintWindow captures of every game window into `logs/` (also when covered),
  posted actions: `vclick x y` (main window, virtual coordinates), `dclick x y` (topmost game dialog, virtual
  client coordinates), `type text` (WM_CHAR to the text box of the topmost game dialog), `dlg id` (WM_COMMAND to
  every dialog, `dlg 1` = OK, also for the open/save dialogs), `menu id`, `close` (all posted: the real mouse and
  keyboard are not touched; `click` and `key` do move them). `-FrameShots n`: the DLL saves the main picture every n s in `game/shots/`.
- From a fresh start to the game world (virtual coordinates): `11:dclick 294 183` (tip of the day, Done),
  `14:vclick 243 303` (New Game), `17:vclick 251 185` (Romans), `19:vclick 558 377` (Done), `23:dclick 280 147`
  (help, Done), then `vclick 558 377` every 4 s through the introduction (at ~37 s: in the fort; `40:dclick 284
  237` closes the help dialog there). In the fort: `vclick 392 379` = automap button, `vclick 513 91` = walk to
  the door. Title screen: `vclick 543 106` = Load Game. Menu ids: 102 Save, 108 Quit (then `dclick 172 70` = Just
  Quit), 202 Pick New Character Name (name box: `type Marcus`, OK = `dclick 239 113`), 700 Help Index.
- `python tools/disasm.py --file sw102_Nethergate.exe <addr> [n]`: Capstone disassembly of the 1.0.2 exe
  (`cd_Nethergate.exe` for the CD's).
- Reaching people without walking: `tools/peek_creatures.ps1` lists the creature table of the running game (entries of
  0x210 bytes from 0x47cc60: PCs first, personality at +0x1a, x/y at +0x2a); `tools/move_party.ps1 -Pos "x,y x,y ..."`
  writes the PCs' positions (and the party position copies 0x4ad484, 0x4a728a); then Wait a Turn (`vclick 353 379`)
  redraws the view. Example: Vibius (Shadow Valley Fort, personality 10) sits at 28,24; from the test save
  `21:vclick 353 379;24:vclick 313 417;26:vclick 380 140` with `move_party.ps1 -Pos "29,24 29,23 27,24 27,23"` at 20 s
  opens his talk window, `29:dclick 284 237` closes the talk help. Town terrain: 4 layers of 64x64 bytes, index
  x*64+y (layer 0 walls and furniture, layer 1 floor).
- While a game dialog is open the main window is disabled: posted clicks still reach it (a real mouse would not)
  and can leave the dialog unclosable, and the game creates no other dialog (FUN_00415c80 checks IsWindowEnabled).

## Status (2026-12-03)

Verified with logs and window captures (window mode, 3440x1440 at 96 dpi, scale 2.64): start without any
screen mode change, title screen, tip of the day, new game (Romans), party creation, help dialogs,
introduction, the game world in Shadow Valley Fort with the three scroll bars in place, mouse mapping exact in
the main window and in the dialogs, CPU 0.9 s in 44 s. Then: the automap (adopted, scaled, bottom left as in the
original), renaming a character (scaled text box, typed name shown in the game), saving to `game\Saves\`
(nothing in Documents), loading it from the title screen ("Save file loaded", new name kept), walking, quit with
"Save first?" dialog and Just Quit (exit code 0). Sounds: every `PlaySoundA` (waves in memory) returns TRUE.

1.0.2 (2026-12-04): the game folder is built from Spiderweb's installer; in Italian the log shows 2870 texts, 1088 exe
string references translated (0 mismatched), 9 talk buttons, 10 riddle boxes hooked, 35 menu items; a CD save loads,
and the talk window with Vibius works as on the CD (description, buttons, lit words, apostrophe, Ask About).

## Translation (Italian)

`[Game] Language=it` in nethergate.ini (default `en`: nothing changes). Pieces:

- Scenario text (`Data/Roman.dat`, `Celt.dat`, `Shared.dat`, `Outdoor.dat`): Exile-style big-endian files, all
  ASCII. Header 0xe42e bytes (town sizes +6, `town_data_size[50][5]` >h at +0xce, `out_data_size[100][2]` at
  +0x89e, the 300 scenario string lengths at +0xe146), then 0xbf40 bytes of names (400 items of 0x54: name +0x12,
  short name +0x30; 256 monster names of 20 at +0x8340; 512 terrain names of 20 at +0x9740), the 300 strings,
  the outdoor sections (record 0x2344, 120 string lengths at +0x1d54, strings), the towns (record 0x2bb0, 140
  lengths at +0x6a8; terrain 0x4000/0x2400/0x1000 by size; 140 strings; talk record 0x5f0, 170 lengths at +0;
  170 talk strings). `town_data_size` = [record+terrain, strings 0-59, 60-139, talk record + talk 0-79, talk
  80-169]. One-byte lengths: every string at most 255 bytes. Loaders `FUN_0041ad40` (town), `FUN_0041c700`
  (outdoor, Shared.dat). The translated files go to `Data\<lang>\`; the DLL redirects the read-only opens there.
- Exe text, in `lang\<lang>.lng` (cp1252): string table (one `LoadStringA`, 256-byte buffer), dialog items (read
  by `GetDlgItemTextA(...,0x100)` in the measuring proc `LAB_00415e70`), menu 1, and `.data` strings found
  through `.reloc` (HIGHLOW entries pointing at a string start): the DLL repoints each reference after checking
  it still points at the English text (`wrapper/src/lang.c`).
- Not translatable as text: words drawn in bitmaps (title screen buttons, the decorative dialog titles such as
  "Introduction", the big stone Done/Cancel buttons). A later step could swap the RT_BITMAP resources
  (`FUN_004263c0`) through a FindResourceA hook.
- Saves hold item records: items carried in an old save keep the language they were picked up in. Other text
  is reread from the current language's files on load.
- `python -I tools/lang.py extract` -> `scratch/lang/en/<block>.tsv` (key = first 10 hex digits of the SHA-1 of
  the English text; one translation per distinct text; blocks `ui_*`, `roman_tNN`, `celt_tNN`, `shared_oNN`...);
  `check` (coverage, lengths, cp1252, printf conversions); `build` (also run by `tools/build.py` for every
  `lang/<lang>/`). Translations: `lang/<lang>/<block>.tsv`, `key<TAB>text`.
- Talk window buttons: a table at 0x4cd000 of 9 entries of 32 bytes (label[16], RECT): Look Name Job Buy Sell
  Record Done Go Back Ask About..., drawn at 0x438441 (1.0.2; DrawTextA, Arial bold 14, left aligned, not clipped),
  hit-tested at 0x411e6a; Look/Name/Job give their first 4 letters as talk keys (0x4120c7). So the table is not an
  X line: `B<n>` lines (units `talk button n`); the DLL points only the drawing at its translated copy and lays the
  rects out again for the measured widths (`patch_talk_buttons`).
- Talk keys. Talk record: 60 nodes of 22 bytes from +0xc8 (personality `>h`, -1 unused; keys of 4 letters at +6
  and +10, `xxxx` none). The talk window (`FUN_00437fe0`) lights every word of 4+ characters of a reply (word
  characters: `'`, `A`..`z`, digits; bytes >= 0x80 separate) whose first 4 letters, lowercased, are a key of the
  town (`FUN_00439200`); "Ask about" compares the first 4 letters typed. So keys must follow the language:
  `lang/<lang>/talk.keys` ("eng<TAB>ita" for all towns, "roman_t28 eng<TAB>ita" for one town), applied by `build`;
  `purc`/`sell` (the Buy/Sell buttons, `DAT_004cff00`) never change. `keys [block] [--context]` reports keys lit in
  English but in no translated reply (DARK) and keys that became equal on different nodes of one person (CLASH).
  With a translation the DLL turns the `cmp byte, 0x27` at 0x4385ec and 0x438bfc into `cmp byte, 0` so that
  "dell'Occhio" lights "Occhio".
- Riddles typed in text boxes (`FUN_0042eb80`, lowercased) are compared by `FUN_0044d620` with English words fixed
  in the exe (shie, helm, glov/gaun, skel/bone, 0/zer0/none, exil, rave, gryp, smil; aleat is a letter code). The
  DLL redirects the 10 `call 0x42eb80` of those cases (0x44e224 ... 0x44f4a1, checked as `push 0x369; call`) to
  `riddle_box`, which turns an answer starting with an `A` entry of the .lng (from `lang/<lang>/answers.txt`,
  "start<TAB>english") into the English word. Not hooked: the letter code (0x44ead1), the generic text node
  (0x44b5bb: compares with scenario strings, already translated) and Ask About (0x412210: talk keys).
- Tips: only strings 3601-3625 are shown (`DAT_004ad3f8` cycles 0..24); the Exile III credits (3310-3322), Blades
  of Exile tips (3654-3682) and alchemy texts (3901-3924) are never shown and stay English.
- Italian conventions: personal names unchanged; Shadowvale = Valle dell'Ombra, Shadow Valley Fort = Forte della
  Valle dell'Ombra, Nether Gate = Portale, century = centuria; `_` is the game's quote mark inside dialogue; button
  labels short; message-area lines about 36 characters.
- Done (2026-12-03, moved to 1.0.2 on 2026-12-04): menus, exe strings, party creation, spells/skills/traits,
  default names, the Roman and Celtic campaigns, the shared towns and the outdoors with their talk keys, the help:
  10304 of 10831 units. Left in English on purpose: editor, Exile III, Mac and shareware texts the full game never
  shows (all of them were left on the CD too).
- Help pages: `lang.py` makes units (blocks `help_t00`..`help_t14`) of the `<p>` paragraphs of `<main>` in the
  pages hlp2html wrote (`help/*.html`) and of the navigation titles: leading/trailing tags, spaces and `&emsp;`
  stay as they are, inner tags become `{0}`, `{1}`... (check: same placeholders, no `<`). Translations in
  `lang/<lang>/help/*.tsv`; `build` writes `help/<lang>/*.html` (pictures from `../`), which the DLL's WinHelp
  hook opens when the language is not en. All 15 pages are translated (2026-12-03); the pictures keep their
  English labels.

## CD build (1.0.1) and 1.0.2

The port moved to the full 1.0.2 on 2026-12-04 (Spiderweb's own installer, a newer build with the readme's
colour-depth fix). The comparison made before, between the CD and the shareware 1.0.2:

Function-by-function diff of the two decompilations (names, addresses, casts and Ghidra temporaries
normalised): no game-logic fix in 1.0.2 worth porting. What differs: the bitmap loader (`FUN_004263c0` /
1.0.2 `FUN_00426430`, reworked resource loading and conversion: the colour-depth fix of the readme; in our
32-bit picture the CD graphics are right), sprite copies with StretchBlt at the same size (CD) instead of
BitBlt (1.0.2, `FUN_00426c30`), the demo-only checks (dialogs 821/822 in the editor, `FUN_00450310`), the
Weap.dat check. The rest is decompiler noise (types, switch labels). Script: a normalising diff over `all.c`
(scratchpad, easy to redo).

## Open

- Not tried: scroll bars in use, keyboard movement, the Help menu (it would open a browser tab), full screen
  (the user wants window-only test runs while they work).
- Publishing (git, README, make_dist.ps1, release) when the user wants it.
