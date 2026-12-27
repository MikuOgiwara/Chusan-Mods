# sdhd-patcher

A mod for SDHD (`chusanApp.exe`) that applies a catalog of byte-level
memory patches, each one switched on or off in `mods\modLoaderConfig.ini`,
section `[patcher]`. All
patches ship **disabled by default** - nothing is applied unless you
explicitly turn it on.

Built against the SDHD mod loader - requires `mod_loader.dll` to be
injected into the game; this mod is a plain DLL dropped into its `mods/`
folder, not something you inject directly.

## How it works

On load, the mod locates every patch site by **byte signature** (AOB scan
via the loader's `ModAPI::scan_pattern`), not by hardcoded offset. Each
patch carries one or more candidate signatures (one per known build
variant), in `src/patch_sigs.inc`. A candidate is used
only if its signature matches the running build **exactly once**; then the
loader's `ModAPI::apply_patch` verifies the current bytes at the site match
what the patch expects before writing anything (so a mismatched/unexpected
build never gets corrupted - the patch is simply skipped and logged
instead).

Because sites are found by code content, the same catalog works across game
versions as long as the patched functions are unchanged; on a version where
SEGA changed that code, the signature simply doesn't match and the patch
stays off with a "no usable signature" log line.

The one exception is `bypass_appuser_check`: the game contains four copies
of that code which differ only in volatile jump/call displacements, so no
byte signature can tell them apart. It lives in a small legacy table gated
on the exact build's `TimeDateStamp`/`AddressOfEntryPoint` and only applies
on the builds listed there (2.47, 2.50, 2.55). It is required since 2.45:
without it the game closes itself when a play starts, with no error. A new game
version needs a new line in that table.

## How to use

1. Build `patcher.dll` (see below) or take it from the release.
2. Copy it into the `mods/` folder next to `chusanApp.exe`, alongside
   `mod_loader.dll`.
3. Start the game once: the `[patcher]` section is written to
   `mods/modLoaderConfig.ini`. Set any patch you want to `1` (everything
   starts at `0`, i.e. disabled):

   ```ini
   [patcher]
   force_free_play_text=1
   skip_map_animation=1
   ```

4. Launch the game.
5. Check `mods/mod_loader.log` for a line per attempted patch:
   `patch '<name>': applied` (worked), or `patch '<name>': skipped (byte
   mismatch)` (this build's code doesn't match what the patch expects -
   nothing was written). Patches left at `0` produce no log line at all.

**Use with care** - these are direct memory writes to the running game
process. Test one patch at a time and confirm the effect before enabling
more.

### Value patches

A few patches (timers, track count) need a value, not just
on/off - each has two keys: the usual on/off gate, plus a matching
`<name>_value` key:

```ini
[patcher]
map_selection_timer=1
map_selection_timer_value=60
```

If the on/off key is `0`, the `_value` key is ignored entirely - nothing
is read or written for that patch.

### Custom FREE PLAY text

```ini
force_free_play_text=1
custom_free_play_text=1
custom_free_play_text_value=All Justice !
```

The text can be up to 127 characters. It is not written over the game's
9-byte "FREE PLAY" string (that would truncate it and corrupt the
neighbouring "CREDIT(S) : "): the `push` of the text and of its length at
the credit display are pointed at a buffer of the mod instead, found by
signature like every other site. The former `custom_free_play_text_length`
keys are gone; the length follows the text.

## Building

Requires MSVC (Win32/x86 target) and CMake. This project vendors its own
copy of `modapi.h` (`vendor/modapi.h`) so it builds standalone, without
needing the mod-loader project checked out - keep it in sync with the mod
loader's `include/modapi.h` if that API changes.

From a Visual Studio "x86 Native Tools" prompt:

```
cmake -B build -A Win32
cmake --build build --config Debug
```

This also builds `patcher-logic-test.exe`, a standalone test for the
patch-catalog lookup and ini-toggle logic (no game required to run it).

An older `mods/patches.ini` is still read the first time, to keep its values.

Copy `build/Debug/patcher.dll` into the
`mods/` folder next to `chusanApp.exe`.
