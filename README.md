# SDHD Mods

Ready-to-use mods for SDHD (`chusanApp.exe`), with their source code: faster
start, quick retry, 99 tracks per credit, a RANDOM tile in every category, and
more.

**Just want to play?** Download the pack in
[Releases](https://github.com/MikuOgiwara/Chusan-Mods/releases): the loader, every mod and a
ready-made settings file. Then follow [Install](#install).

| repository | |
|---|---|
| **Chusan-Mods** (here) | the mods, their documentation, the pack |
| [Chusan-Mod-Loader](https://github.com/MikuOgiwara/Chusan-Mod-Loader) | the loader, `mod_loader.dll` |
| [Chusan-SDK](https://github.com/MikuOgiwara/Chusan-SDK) | write your own mods |

Tested on SDHD 2.55. Also made for 2.50 and 2.47. Other versions may work: nothing is tied to a
version, and a mod that does not recognise the game leaves it alone and says
so in `bin\mods\latest.log`.

This mod loader is the result of several months of hard work and reverse engineering of CHUNITHM!

The mod loader can run alongside the game and will support future versions of CHUNITHM (as long as SEGA doesn't change everything, lol).

## IF YOU DON'T KNOW HOW TO READ ASK A AI.

## What is in the pack

| path | |
|---|---|
| `mod_loader.dll` | the loader |
| `mods\` | the mods, their settings file `modLoaderConfig.ini`, and their documentation |
| `screenfit\` | one more mod, with its own README (it needs your screen size first) |
| `VERSION.txt` | build date and checksum of every file |

## The mods

One page per mod in [`Documentation`](Documentation/README.md).

| mod | what it does |
|---|---|
| [**patcher**](Documentation/patcher.md) | game tweaks (timers, audio, display checks, free play text...), all off until you turn them on |
| [**quick_retry**](Documentation/quick_retry.md) | restart a track, end it, or go back to song select, with keys or the card |
| [**freedom_mod**](Documentation/freedom_mod.md) | 99 tracks per credit, leave from song select, dans and online battle anytime |
| [**score_upload**](Documentation/score_upload.md) | each track sent to the server right after it ends |
| [**timesave_mod**](Documentation/timesave_mod.md) | skips the screens that only make you wait |
| [**fastboot_mod**](Documentation/fastboot_mod.md) | the game starts in about 28 seconds instead of 76 |
| [**leveldecimal_mod**](Documentation/leveldecimal_mod.md) | a second LEVEL category for one chart constant (`LEVEL 13.1`) |
| [**betterrandom_mod**](Documentation/betterrandom_mod.md) | a RANDOM tile at the end of every category, drawing in that category only |
| [**autoretry_mod**](Documentation/autoretry_mod.md) | a track ended by a skill restarts by itself instead of failing |
| [**resulthold_mod**](Documentation/resulthold_mod.md) | the score screen stays longer, to take a picture |
| [**score_countdown**](Documentation/score_countdown.md) | the SCORE at the top of the play screen starts at the maximum and goes down with every point lost |
| [**prefetch_mod**](Documentation/prefetch_mod.md) | faster start: the game files are read ahead of the game |
| [**headphone_audio**](Documentation/headphone_audio.md) | clean sound on headphones and PC speakers: no more cabinet bass boost |
| [**screenfit_mod**](Documentation/screenfit_mod.md) | lanes as wide as the keys on a screen smaller than 32" |

## Install

You need a working SDHD setup started with segatools (`start.bat` /
`inject_x86`), and the Microsoft Visual C++ 2015-2022 Redistributable (x86).

1. Close the game.
2. Copy `mod_loader.dll` into the game's `bin\` folder, next to
   `chusanApp.exe`.
3. Copy the `mods\` folder into `bin\` too, so the DLLs end up in
   `bin\mods\`. It already contains a ready-to-use `modLoaderConfig.ini`
   (every mod on, basic logs, patcher tweaks off). If you already have a
   `modLoaderConfig.ini`, keep yours.
4. Open `start.bat` with Notepad and add `-k mod_loader.dll` to the line that
   starts `chusanApp.exe`:

   ```
   inject_x86 -d -k chusanhook_x86.dll -k mod_loader.dll chusanApp.exe
   ```

5. Start the game. The first start is a few seconds slower.

To leave a mod out, do not copy its DLL (or delete it from `bin\mods\`),
or turn it off in `modLoaderConfig.ini` without deleting it: add a `[mods]`
section with the line `<file>.dll=0`, for example `prefetch_mod.dll=0`.
To remove everything, delete `-k mod_loader.dll` from `start.bat`.

## Settings

All the settings of all the mods are in one file, `bin\mods\modLoaderConfig.ini`.
To change one:

1. Close the game.
2. Open the file with Notepad.
3. Change the number on the line you want, under the name of the mod in
   `[brackets]`.
4. Save, and start the game.

Every setting is explained in the page of its mod. `0` means off, `1` means
on.

## SDHD 2.55: the game closes when you start a play

The game needs the AppUser patch. It is already on in this pack
(`bypass_appuser_check=1` under `[patcher]`). **If you keep your own
`modLoaderConfig.ini`, set it to `1` yourself**, or the game closes by itself
right after the attract screen, with no error message.

## After a game update

A new `chusanApp.exe` is picked up automatically. If a mod stops working
after an update, its line in `bin\mods\latest.log` says what it could not
find.

## Something does not work

1. Note roughly what you did and **the time** it happened.
2. **Before starting the game again**, keep these two files from `bin\mods\`
   (the first one is recreated at each start):
   - `latest.log`
   - `modLoaderConfig.ini`

   If the game crashed there is also a `crash-<date>.dmp`: keep it, but do not
   post it in public, it is a piece of the game's memory and can contain
   account data.
3. Open an issue on this page and attach the log and the settings file.

Never send `score_upload_request_dump_*.json` files: they contain your
account key (they only exist if you turned `request_dump` on).

Some controllers do not have a proper cell indicator (Tasoller+ needs more
documentation, thx @qyuang).

## Build from source

You need Visual Studio 2022 with "Desktop development with C++". The game is
32-bit, so `-A Win32` is required.

```
git clone --recursive https://github.com/MikuOgiwara/Chusan-Mods.git
cd Chusan-Mods
cmake -B build -A Win32
cmake --build build --config Release
```

`--recursive` also downloads the SDK, in `sdk\`. GitHub's "Download ZIP" does
not contain it. If you already cloned without it, run
`git submodule update --init`.

The DLLs are in `build\mods\<mod>\Release\`. To build only one mod, run the
same two `cmake` commands in its folder. Each mod in [`mods`](mods) has a
README that explains how it works, except prefetch_mod, explained in its page
of the documentation.

The mods need a loader at least as recent as the one of the latest pack.

## Disclaimer

Unofficial, not affiliated with or endorsed by SEGA. No game file is included.
Provided as is, without warranty of any kind; use it at your own risk and make
sure your use complies with the terms of the game and the law that applies to
you.
