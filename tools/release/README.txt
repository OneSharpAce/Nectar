{# The players' README. make-release.ps1 writes one for each download
   (tools/release/pack.py): lines after {windows}, {linux} or {mac} only in
   that one's, after {linux mac} in both of those, after {all} in every one.
   These lines (to the closing #}) are left out. #}
{all}
NECTAR - HuniePop on the 3DS
============================

A fan port of HuniePop for the 3DS and 2DS family. Nothing from the game comes
with Nectar: the setup makes the 3DS files from your own copy, on your computer.
Unofficial: not affiliated with or endorsed by HuniePot or Nintendo.


WHAT YOU NEED
-------------
  - A 3DS or 2DS with custom firmware (Luma3DS) and the Homebrew Launcher.
    A New 3DS / New 2DS XL runs it best.
    (No need to run DSP1 first: Nectar makes sd:/3ds/dspfirm.cdc, the sound
    firmware, from your console the first time if it isn't there.)
{windows}
  - HuniePop for Windows (Steam or GOG), installed on your PC.
{linux}
  - HuniePop from Steam or GOG: installed (Linux, or Windows through
    Proton), or just GOG's installer for it (Linux's .sh or Windows' .exe).
  - 64-bit Linux from 2022 on (Ubuntu 22.04, Debian 12, Fedora 36, SteamOS 3
    or newer).
{mac}
  - HuniePop from Steam or GOG: installed, or just GOG's installer for it
    (the Mac's .dmg or Windows' .exe).
  - macOS 12 Monterey or newer, on an Apple Silicon or Intel Mac.
{all}


SETTING UP
----------
{windows}
1. Unzip Nectar-Windows.zip into a folder (don't run it from inside the zip).
   Not in OneDrive (often the Desktop and Documents): the setup makes about
   800 MB of files there. If it's in OneDrive, or somewhere Windows won't
   let it save, the setup says so and can move itself to your user folder.

2. Double-click "Nectar Setup.exe" and go down the window:

   1  Your game      Found by itself (a green check). If not, press
                     "Find HuniePop.exe" and pick it in your game's folder.
{linux}
1. Extract Nectar-Linux.tar.gz into a folder (your file manager's Extract
   Here, or tar -xzf Nectar-Linux.tar.gz). The setup makes about 800 MB of
   files there.

2. Run "Nectar Setup" in the Nectar folder (double-click it; if your file
   manager opens it as text, right-click > Run as a Program, or in a
   terminal: ./"Nectar Setup"). Go down the window:

   1  Your game      Found by itself (a green check). If not, press
                     "Find HuniePop..." and pick HuniePop.x86_64 in your
                     game's folder (HuniePop.exe for a Proton or Wine
                     copy), or GOG's installer: the setup unpacks the
                     game's files from it (no need to install it).
{mac}
1. Double-click Nectar-Mac.zip: it unzips to a Nectar folder with
   "Nectar Setup" in it. You can move Nectar Setup to Applications.

2. Open "Nectar Setup". The first time, macOS says it can't check it
   (Nectar isn't signed with a paid Apple certificate): press Done, open
   System Settings > Privacy & Security, scroll down to "Nectar Setup was
   blocked" and press Open Anyway, then Open. Only the first time.
   Go down the window:

   1  Your game      Found by itself (a green check). If not, press
                     "Find HuniePop..." and pick HuniePop.app, or GOG's
                     installer: the setup unpacks the game's files from it
                     (no need to install it).
{all}

   2  Where do you play?   Pick one:
{windows}
        Azahar (emulator)  Found by itself. If you see a red X, start
                           Azahar once, close it, and come back (or press
                           "Find azahar.exe").
        3DS (SD card)      Put your 3DS's SD card in your PC. It's found by
                           itself; if you see a red X, the note says why.
{linux mac}
        Azahar (emulator)  Found by itself. If you see a red X, start
                           Azahar once, close it, and come back (or press
                           "Find Azahar...").
        3DS (SD card)      Put your 3DS's SD card in your computer. It's
                           found by itself; if you see a red X, the note
                           says why.
{all}
        3DS (Wi-Fi, ftpd)  Open ftpd on your 3DS and type the address it
                           shows at the top (like 192.168.1.20:5000).

      For Azahar, "Also install Nectar.cia" adds Nectar to Azahar's game
      list (the setup asks you to close Azahar first).

      A green check means it's ready. A red X means it isn't: rest the
      mouse on the note to see what to do.

   3  Extras         Tick what you want:
        - Copy my PC save to the 3DS (it replaces the save Nectar has
          there; a save already there is kept as a .bak copy first).
        - The 10th anniversary art (HuniePot's, by Ninamo and Kopianget;
          downloaded).
        - The "Nude During Sex (Enhanced Art)" mod by Zoiney (only if your
          game doesn't have it already). Press "Download from mega.nz" and
          download it in your browser: the setup finds it in your Downloads
          folder and checks it's the mod. Got it somewhere else? "Pick the
          file..." (a .rar, .zip or .7z, or its resources.assets).

3. Press "Convert and Install". It makes the files from your game, then
   puts them where you play. The first time takes several minutes. When
   the line at the bottom turns green, it's done and tells you what's next:
     Azahar   start Nectar in Azahar (File > Load File... >
              sdmc/3ds/nectar/nectar.3dsx, or Nectar in its game list if
              the CIA was installed).
{windows}
     SD card  eject the card (Eject in File Explorer), put it in your 3DS
              and start Nectar from the Homebrew Launcher.
{linux}
     SD card  eject the card (Eject in your file manager), put it in your
              3DS and start Nectar from the Homebrew Launcher.
{mac}
     SD card  eject the card (Eject in Finder), put it in your 3DS and
              start Nectar from the Homebrew Launcher.
{all}
     Wi-Fi    close ftpd and start Nectar from the Homebrew Launcher.
              Only what changed is sent. If the Wi-Fi drops, press
              "Convert and Install" again: it goes on where it stopped.

Run the setup again any time to add the art or the mod. Each install also
removes old files Nectar no longer has from the 3ds/nectar folder there; it
keeps your saves, Settings, the game's logs, and the Kickstarter and
uncensored patch files. Advanced > "Clean install (send everything again)"
sends every file again, for when something seems wrong with the files.

{windows}
The setup keeps its own files in %LOCALAPPDATA%\Nectar, outside the Nectar
folder: the converter's cache, the art and the mod, the places it found,
{linux}
The setup keeps its own files in ~/.local/share/Nectar, outside the Nectar
folder: the converter's cache, the art and the mod, the game's files
unpacked from an installer, the places it found,
{mac}
The setup keeps its own files in ~/Library/Application Support/Nectar: the
converter's cache, the art and the mod, the game's files unpacked from an
installer, the places it found,
{all}
the save backups it makes, and its logs. So a new Nectar download converts
quickly and nothing is downloaded twice. Advanced > "Delete the cache when
{windows}
done" deletes the cache, art and mod (about 700 MB) after each install, for
{linux mac}
done" deletes the cache, art and mod, and the game unpacked from an
installer (about 700 MB, 1.6 GB with the game), after each install, for
{all}
when you'd rather have the space (converting again then takes about 15
minutes longer). Done with Nectar for good? Delete that folder too.

{windows}
Copying it yourself: Advanced > "Convert files for manual installation"
makes the "3ds" folder beside the setup without installing it
(Advanced > "Open the 3ds folder" shows it). Copy it to the root of your SD
card, merging it with the 3ds folder already there.
{linux}
Copying it yourself: Advanced > "Convert files for manual installation"
makes the "3ds" folder beside the setup without installing it
(Advanced > "Open the 3ds folder" shows it). Copy it to the root of your SD
card, merging it with the 3ds folder already there.
{mac}
Copying it yourself: Advanced > "Convert files for manual installation"
makes the "3ds" folder in the Nectar folder in your home folder (~/Nectar)
without installing it (Advanced > "Open the 3ds folder" shows it). Copy it
to the root of your SD card, merging it with the 3ds folder already there.
Nectar.cia is in ~/Nectar too.
{all}

A HOME Menu icon on a 3DS: install Nectar.cia with FBI or another CIA
installer. Installing to the SD card or over Wi-Fi puts the new one in the
card's cias folder (and removes old copies of Nectar's CIA there and at the
card's root); if Nectar is already on the HOME Menu, the setup says so:
install the new Nectar.cia again after every update, or the HOME Menu icon
keeps running the old version. The 3ds folder is still needed: it holds the
game's files.


CONTROLS
--------
Touch works everywhere, as the mouse does on the PC. The buttons do too:

  D-pad   move the frame between buttons, items and slots;
          left / right at the end of a row turns to the next page or tab
  A       press what the frame is on; pick up an item, drop it
  B       back, close; put a held item back where it was
  X       open or close the HunieBee (the phone)
  L / R   switch the HunieBee's apps (in the gallery: the girl)
  ZL / ZR turn pages (New 3DS); on a screen without pages, its bottom arrows
  Y       a photo's other versions in the gallery
  START   a menu: Return to Title or Exit Game (what wasn't saved since
          your last travel is lost); START again or B closes it

The puzzle: A on a token grabs it, each D-pad press slides it one square
along its row or column, A lets go, B puts it back.


THE DROP BOXES
--------------
Pick something up and a box slides down from the top of the bottom screen.
Drop the item on it to:
  Give to <girl>   gifts, food and drinks, and a date's gifts
  Toss Item        an item in the Inventory
  Buy for ...      an item in the Store
  Upgrade for ...  a trait in Traits
  Travel           a girl in the Girl Finder: go to where she is
                   (a tap on her only shows where that is)
Let go anywhere else and it goes back. With the buttons: A picks it up, Up
moves it onto the box, A drops it, B puts it back.


HIDDEN SETTINGS
---------------
On the title screen, press:

    Up, Up, Down, Down, Left, Right, Left, Right, B, A

Settings then shows extra pages after the usual ones: the Nude Mod (with the
mod), nude, puzzle, food and drink, Munie and Hunie cheats, and Hidden Menus
(Always Show skips the code).


REPORTING PROBLEMS
------------------
Send what you did and what happened, with sd:/3ds/nectar/nectar-log.txt.
For setup problems, send setup.log (Logs > View latest log in the setup
shows it; Logs > Open log folder opens the folder it's in), and any other
log it names from that folder.

Credits are in the game (Credits on the save menu); third-party notices are
in THIRD-PARTY.txt.

HuniePop is (c) 2015 HuniePot. Its art, characters, music, voices and text
are HuniePot's: Nectar shows them from your own copy and doesn't come with
any of them. The 10th anniversary art is HuniePot's too, and the "Nude
During Sex (Enhanced Art)" mod is Zoiney's. Nectar doesn't come with either:
the setup downloads the art if you tick it, and you download the mod
yourself. Nintendo 3DS is a trademark of Nintendo. Nectar's own code is
under the MIT License (Copyright (c) 2026 OneSharpAce).
