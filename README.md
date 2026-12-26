<p align="center"><img src="docs/media/banner.png" alt="Nectar: Nintendo 3DS Port" width="100%"></p>

**HuniePop on the Nintendo 3DS.** Nectar is a fan-made native port of
HuniePop for the 3DS and 2DS family, written from scratch in C++. It plays
the PC game's dates, puzzles, phone and gallery on two screens, with touch
or buttons, and reads and writes the PC game's own save files.

> **No game files are included.** Nectar's code and downloads hold none of
> HuniePop's art, music, voices or dialogue. Nectar Setup makes the 3DS files
> from **your own copy** of the game (Steam or GOG), on your PC. The
> screenshots on this page show HuniePop's art (© HuniePot) running in
> Nectar. HuniePop is an adult game: 18+ only.

<p align="center">
  <img src="docs/media/title.png" width="300" alt="The title screen on both screens">
  <img src="docs/media/location.png" width="300" alt="A location: the girl on the top screen, the action menu on the bottom">
  <img src="docs/media/date-puzzle.png" width="300" alt="A date: the girl and the meters on top, the puzzle board below">
</p>

## Contents
- [Features](#features)
- [Gallery](#gallery)
- [What players say](#what-players-say)
- [Installation](#installation)
- [Controls](#controls)
- [Deviations from the PC game](#deviations-from-the-pc-game)
- [Building from source](#building-from-source)
- [Design](#design)
- [Credits](#credits)
- [License](#license)
- [Legal](#legal)

## Features
- **The whole game.** Every girl, place, talk, date, gift, text message,
  trait, ending and secret girl, with the PC game's rules, timings and
  random numbers, so the same seed gives the same boards.
- **Your PC save works.** Nectar reads and writes the PC game's
  `HuniePopSaveData1.game`, so a save can go from PC to 3DS and back
  (`HuniePopSaveData.game` when your copy is the January 23, 2015 build).
  With no game started, Nectar offers to load a save from HuniePop3DS
  (another 3DS port).
- **Two screens.** The girl and her place on the top screen; the menus,
  the phone, the gifts and the puzzle board on the touch screen.
- **Touch or buttons.** Everything the mouse does on the PC is a tap or a
  drag; the whole game can also be played with the buttons alone.
- **800px top screen** on every console but the original 2DS, for the art
  at twice the width of the standard 400px mode (Settings switches it).
- **Stereoscopic 3D.** The places, the girls and the gallery photos get
  depth with the 3D slider, in two styles (Curved or Layers).
- **The photo gallery**, with the PC game's alternates, censored or
  uncensored as your save is.
- **10th-anniversary extras** (optional, downloaded by Setup): Audrey's
  bonus photo and the anniversary cover as a gallery page of its own.
- **Censorship** in Settings, and **hidden settings** behind a button code:
  cheats (nudity, moves, sentiment, passion, food and drink, money and
  hunie) and support for a fan-made texture mod.
- **A HOME Menu icon** through the CIA, which holds the app only. The game's
  files stay on the SD card.

## Gallery
| Drag to buy in the Store | Drag a girl to travel to her |
|:---:|:---:|
| <img src="docs/media/store-drag.gif" width="360" alt="An item dragged from the Store onto the Buy box"> | <img src="docs/media/girl-finder-drag.gif" width="360" alt="A girl's portrait dragged from the Girl Finder onto the Travel box"> |
| **A match on a date** | **The save picker** |
| <img src="docs/media/date-match.gif" width="360" alt="Three tokens matched on the date board"> | <img src="docs/media/save-picker.png" width="360" alt="The title's save picker: one save at a time with arrows"> |
| **The HunieBee's Store** | **The Girl Finder** |
| <img src="docs/media/store.png" width="360" alt="The Store app on the bottom screen"> | <img src="docs/media/girl-finder.png" width="360" alt="The Girl Finder app on the bottom screen"> |
| **The 10th Anniversary page** | |
| <img src="docs/media/gallery-anniversary.png" width="360" alt="The gallery's 10th Anniversary page"> | |

Captured in the Azahar emulator in the 400px mode.

## What players say

> Finished HuniePop (Nectar) 100% last night. Great project and great
> gameplay, mods and cheats ran perfectly, everything graphically looked
> amazing! Everything was well done from beginning to end!
>
> — **Popper_26**, December 2026 (a full 100% playthrough)

## Installation
**You need:**
- a 3DS or 2DS with custom firmware (Luma3DS) and the Homebrew Launcher
  (a New 3DS or New 2DS XL runs it best), or the Azahar emulator;
- HuniePop from Steam or GOG, and a computer with Windows, Linux (64-bit,
  2022 on) or macOS 12 or newer. On Windows, the installed Windows game; on
  Linux and Mac, any installed copy (Windows, Linux or Mac) or just GOG's
  installer for it.

<p align="center"><img src="docs/media/setup-ready.png" width="360" alt="Nectar Setup's window"></p>

**Steps:**
1. Download Nectar from the [Releases](../../releases) page for your
   computer and unpack it:
   - **Windows:** `Nectar-Windows.zip`, unzipped into a folder (not inside
     OneDrive: Setup makes about 800 MB of files there). Run **Nectar
     Setup.exe**.
   - **Linux:** `Nectar-Linux.tar.gz`, extracted into a folder. Run
     **Nectar Setup** in it.
   - **Mac:** `Nectar-Mac.zip`, double-clicked. Open **Nectar Setup**. The
     first time, macOS blocks it (it isn't signed with a paid Apple
     certificate): open System Settings > Privacy & Security and press
     **Open Anyway**. Its files go in `~/Nectar`.
2. Go down Setup's window:
   1. **Your game:** found by itself, or pick it (`HuniePop.exe`,
      `HuniePop.x86_64` or `HuniePop.app`). On Linux and Mac you can also
      pick GOG's installer (`.sh`, `.dmg` or the Windows `.exe`): Setup
      unpacks the game's files from it.
   2. **Where you play:** Azahar, your 3DS's SD card in your PC, or your
      3DS over Wi-Fi (run ftpd on the 3DS and type the address it shows).
      For Azahar, Setup can also install `Nectar.cia` in its game list.
   3. **Extras:** copy your PC save, download the 10th-anniversary art,
      and an optional texture mod.
3. Press **Convert and Install**. The first time takes several minutes.
4. Start Nectar from the Homebrew Launcher (or Azahar). For a HOME Menu
   icon, install `Nectar.cia` with FBI or another CIA installer (Setup puts
   it in the card's `cias` folder). Install the new CIA again after every
   update.

Run Setup again to add the extras or after an update. Your saves and
settings are kept. Nectar makes the sound firmware (`sd:/3ds/dspfirm.cdc`)
from your console the first time if it isn't there.

When Nectar finds files made by an older Setup, it asks you to run the new
Setup once; when its HOME Menu copy is older than its files, it asks you to
install the new `Nectar.cia`.

## Controls
Touch works everywhere, as the mouse does on the PC. The buttons do too:

| Button | Does |
|---|---|
| D-pad | moves the frame between buttons, items and slots; at a row's end, turns the page or tab |
| A | presses what the frame is on; picks up or drops an item |
| B | back, close; puts a held item back |
| X | opens or closes the HunieBee (the phone) |
| L / R | switches the HunieBee's apps (in the gallery: the girl) |
| ZL / ZR | turns pages (New 3DS) |
| Y | a photo's other versions in the gallery |
| START | the menu: Return to Title or Exit Game |

**The drop boxes.** Pick something up and a box slides down from the top of
the touch screen. Drop the item on it to give it to her, toss it, buy it,
upgrade a trait or travel to a girl. Let go anywhere else and it goes back.

**On a date**, drag a token along its row or column. With the buttons, A
grabs a token, the D-pad slides it, and A lets go.

**Hidden settings:** on the title screen press Up, Up, Down, Down, Left,
Right, Left, Right, B, A.

## Deviations from the PC game
Nectar follows the PC game as closely as the 3DS allows. Where it plays
differently, [docs/DEVIATIONS.md](docs/DEVIATIONS.md) lists each change and
why. In short:
- Everything you click on the PC is a tap, and buying, upgrading, tossing,
  giving and traveling are drags onto a drop box. A tap only looks, so a
  stray touch never spends money.
- Swipes and page dots turn pages; a menu on START guards against closing
  the game by accident.
- Kyu's two lines about opening the phone say "press X" and "bottom", in her
  own voice.
- The 10th-anniversary art adds a fifth photo for Audrey and a page of its
  own.
- Settings the PC lacks: the 800px or 400px screen, the girls' size, the 3D
  style, the gift column's side, the message light and the drift.

## Building from source
Nectar builds on Windows. Nothing from HuniePop is needed to build it; the
converter makes the game's files later, from a player's own copy.

**You need:**
- [devkitPro](https://devkitpro.org/wiki/Getting_Started) with the 3DS
  packages (`3ds-dev`), installed to `C:\devkitPro`. If it's elsewhere, set
  `NECTAR_DKP_BASH` to its `msys2\usr\bin\bash.exe`.
- A host C++17 compiler with CMake and Ninja, for the converter and the
  tests. The scripts find CLion's bundled MinGW, CMake and Ninja; otherwise
  set `NECTAR_HOST_CMAKE`, `NECTAR_HOST_CXX` (g++) and `NECTAR_HOST_NINJA`
  to their full paths.
- PowerShell (Windows PowerShell 5.1 or PowerShell 7).
- For the release package: `bannertool` and `makerom` (set
  `NECTAR_BANNERTOOL` and `NECTAR_MAKEROM`, or put them on PATH), Python 3
  with Pillow (`pip install pillow`) and the .NET 10 SDK (for Nectar Setup).
- For the Linux and Mac downloads: a run of the **Linux and Mac programs**
  workflow on GitHub (Actions; `.github/workflows/desktop.yml`). It builds
  the converter, innoextract and Nectar Setup (`tools/setup-x`, Avalonia on
  .NET 8) for both; put its two downloads in a folder and pass it to
  `make-release.ps1 -Desktop`, which seals the Mac app with `rcodesign`
  (set `NECTAR_RCODESIGN`, or put it on PATH). The converter and its tests
  also build on Linux and macOS with CMake alone
  (`cmake -S . -B build -G Ninja`).

**Build:**
```powershell
./tools/build.ps1 test           # host build (converter, tools) and the unit tests
./tools/build.ps1 3ds -Ship      # the players' build: build/3ds-ship/app/nectar.3dsx
./tools/build.ps1 3ds -Release   # testers' build, with the debug keys
./tools/build.ps1 3ds            # debug build
./tools/make-release.ps1         # everything, then x_release/Nectar-Windows.zip (with the CIA) and nectar-src.zip
./tools/make-release.ps1 -Desktop x_release/desktop   # also Nectar-Linux.tar.gz and Nectar-Mac.zip
```

**Convert and run without Setup:**
```powershell
# Convert your own copy into work/t2/content (-Data defaults to GOG's install folder).
./tools/convert-content.ps1 -Data "D:\Games\HuniePop\HuniePop_Data"
# Copy it and the app to Azahar's SD card, an SD card, or a 3DS over Wi-Fi (ftpd).
./tools/deploy-content.ps1 -App
./tools/deploy-content.ps1 -Sd E:\ -App
./tools/deploy-content.ps1 -Ftp -Ip 192.168.1.20 -App
```
Or use `build/host/tools/nectar-convert/nectar-convert.exe` directly; run
it with no arguments for its commands. The game's log goes to
`sd:/3ds/nectar/nectar-log.txt`.

**Layout of the source:**
```
app/         the 3DS executable and its CIA settings
core/        the game: scenes, puzzle, phone apps, gallery, saves in play
platform/    the platform layer: the 3DS backend and a headless one for tests
formats/     the file formats shared by the converter and the game
save/        the PC save format (.NET BinaryFormatter), read and written
converter/   the PC converter: reads the game's Unity 4.2 files directly
layouts/     the screen layouts and the 3D depth files
tools/       build and deploy scripts, nectar-convert, Nectar Setup, helpers
tests/       host unit tests
third_party/ stb_image, stb_vorbis, rg_etc1
art/         Nectar's own art (icon, banner) and the stylus
docs/        DESIGN.md, DEVIATIONS.md and the pictures on this page
```

## Design
HuniePop always felt like it should be a touchscreen game.
[docs/DESIGN.md](docs/DESIGN.md) is the short story of why Nectar exists and
why its screens and menus work the way they do.

## Credits
| | |
|---|---|
| **UI Design** | OneSharpAce, Plushymehere, AndreiGAO, elliott_the_guy |
| **Programming** | OneSharpAce, Claude Code |
| **Initial Implementation** | Plushymehere |
| **Community Organization** | AndreiGAO |
| **Testing** | The many members of the HuniePop 3DS Project Discord |
| **Motivation / Encouragement** | ratking |
| **Stylus cursor** | globalreject ([Normal.cur](https://www.rw-designer.com/cursor-detail/7091), CC BY) |
| **DSP firmware dump** | based on [DSP1](https://github.com/zoogie/DSP1) by zoogie |
| **10th Anniversary art** | Ninamo (Audrey), Kopianget (the cover): HuniePot's art, downloaded by Setup |
| **Nude During Sex (Enhanced Art) mod** | Zoiney (optional, downloaded by the player) |
| **Special thanks** | HunieDev, for making HuniePop |

HuniePop itself is © 2015 HuniePot: designed, programmed and written by
Ryan Koons, with its art, music and voice team named in the game's own
credits.

Nectar's code was written with the help of AI: Claude (Claude Code, by
Anthropic) helped write it.

Third-party code and art: [THIRD-PARTY.md](THIRD-PARTY.md).

## License
Nectar's code is under the [MIT License](LICENSE), Copyright (c) 2026
OneSharpAce. Third-party code keeps its own licence (see
[THIRD-PARTY.md](THIRD-PARTY.md)). The license covers Nectar's code only:
not HuniePop, the files Nectar Setup makes from it, or the screenshots in
`docs/media`, which show HuniePot's art.

## Legal
- Nectar is a fan project. It is **not affiliated with, endorsed by or
  connected to HuniePot** or HunieDev. HuniePop and its characters, art,
  music, voices and text are © 2015 HuniePot.
- The code and the release downloads contain **none of HuniePop's files**.
  You need your own copy of the game; Nectar Setup converts it on your PC.
  The code names the game's own parts (its scenes, sprites, fields, places
  and girls) so the converter and the game can find them in your copy, and
  quotes the few words of the game that Nectar changes.
- Apart from that, the repository's only HuniePop material is the
  screenshots and clips on this page and in [docs/DESIGN.md](docs/DESIGN.md)
  (the `docs/media` folder). They show HuniePop running in Nectar,
  converted from a legally owned copy, so the art in them is HuniePot's
  (the 10th Anniversary page shows HuniePot's anniversary cover). They're
  here only to show what the port looks like. Nectar Setup's window and
  Nectar's icon and banners are the project's own.
- **Never share the converted files** (the `3ds/nectar/content` folder) or
  builds that include them. They hold the game's content.
- Contributions that include game files, converted content or anything
  extracted from the game are not accepted.
- The 10th-anniversary art is HuniePot's. Nectar Setup downloads it from
  where it's posted (the HuniePop wiki and HuniePot's Google Drive); it
  isn't in this repository or the downloads.
- The Nude During Sex (Enhanced Art) mod is Zoiney's. Nectar doesn't include
  or host it: Setup opens its download page and the player downloads it.
- Nintendo 3DS and Nintendo 2DS are trademarks of Nintendo. Nectar is
  unofficial homebrew, not affiliated with or endorsed by Nintendo.
