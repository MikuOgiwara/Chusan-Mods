# leveldecimal-mod

Song select: adds a second LEVEL category, right of the game's own, that
shows the songs of **one chart constant** (14.0, 14.1, ... 14.9) instead of a
whole level.

- It follows the LEVEL category: LEVEL on 14 or 14+ puts it in the 14s; it
  keeps its decimal while the whole level stays the same, else it starts at
  the first decimal of the new level that has songs.
- On it, the level buttons (the same ones that change LEVEL 14 -> 14+ on the
  game's category) move **one decimal** at a time. Decimals without songs are
  skipped. Going past .9 or below .0 moves to the next whole level, and the
  LEVEL category moves with it.

Built with the SDK only (`scan_pattern`, `read_memory`, `write_memory`,
`install_mid_hook`, `get_config_int`, `log`); nothing is hardcoded.

## Settings

`mods\modLoaderConfig.ini`, section `[leveldecimal_mod]` (written on first
launch, read when the game starts):

| key | default | effect |
|---|---|---|
| `enabled` | `1` | `0` = the mod does nothing |
| `trace` | `0` | `1` = logs where the category is built and every decimal step |
| `header` | `1` | `1` = the mod's category is named with its decimal (`LEVEL 14.3`), `0` = it keeps the game's name |

## How it works

The game has one LEVEL category (entries of category type 7). Its builder
(`buildLevel(list, index)`) reads the selected level filter (play option
0x16, an index into the `PlayOptionSelectMusicFilterLv` table), takes that
record's level range (x100: `LEVEL 14` = 1400..1449) and collects the songs
in it. The list builder calls the category builders one after the other with
an increasing index; every builder grows the list when its index is past the
end. On the LEVEL category the difficulty buttons change the level filter
instead of the difficulty, then the game rebuilds the first type 7 category.

The table has a fixed number of records in the game's code (an array of 32
in the option object), so a decimal cannot be added as a new record. The mod
uses the game's own builder instead:

1. **Insert.** Hook on the builder called right after `buildLevel` in the
   list builder (checked by its return address): the mod builds its category
   at that index, and adds one to the index (the stack argument and `ebx`),
   so every following category moves by one.
2. **Build one decimal.** For the time of one `buildLevel` call, the selected
   record's range is narrowed to the decimal (14.3 = 1430..1439), then put
   back. A hook in the builder's "no song" branch tells whether the category
   came out empty.
3. **Follow.** Hook on the game's "rebuild the LEVEL category": the mod
   rebuilds its own with the same whole level.
4. **Step.** Hook at the entry of the level buttons handler: when the
   category on screen is the mod's, the mod moves one decimal in the
   direction of the button (building until one has songs), writes the level
   filter that holds that decimal, and calls the game's own "level filter
   changed" function, which rebuilds the LEVEL category and refreshes the
   screen. The game then handles the same press for its own filter; if it
   moves it, that move is undone (hook on "level filter changed"). The step
   does not depend on what the game allows for its own filter: it refuses to
   go past its last one, which stopped the decimals there (2.47: stuck at
   15.1 with charts up to 15.7).

5. **Lit buttons.** The game lights a level button when its own filter can
   still move that way; it reads the filter from the screen's working copy
   of the options, which the buttons handler reloads before using it. Hook
   on that check: on the mod's category the copy gets a filter from the
   middle of the table (both buttons lit), on any other category the real
   one.

6. **Back on the decimal category after a song.** When song select comes
   back, the game looks for the last selection through the categories and
   takes the first one that holds it - its own LEVEL category, which comes
   before ours (reported: "after a song from the decimal folder I come back
   on the non-decimal one"). Hook on "a song was decided": the mod notes
   whether the cursor was on its category. Hook right after the game's
   search: when it was, the mod looks for the same chart (music id,
   difficulty) in its category and replaces the two results of the search
   (category index, entry index) in the game's frame. If the chart is not in
   the decimal category any more, the cursor stays where the game put it.
   Both hooks sit a few instructions after betterrandom's on the same code,
   and their signatures leave wildcards over the bytes that mod patches, so
   the two work together in either load order.

Everything is read from the game's code (`src/sites.h`): the builder, the
options and filter index inside it, the table and its record fields from the
two getters the builder calls, the list builder site, the screen's current
category and list offsets (they differ between 2.47 and 2.50).

## Known limits

- The cursor restore (point 6) is built and passes the byte tests on 2.47 /
  2.50; **not run in game yet**.

- The header shows the category **name**, which the builder copies from the
  filter record's text (`LEVEL 14＋`). For its own category the mod points
  that text, for the time of the build, at its own string: the game's name up
  to its last space, then the decimal (`LEVEL 14.3`). The text field is an
  offset into a string pool; the pool base is taken from the game's own text
  getter.
- The LEVEL category goes to the filter that holds the decimal (14.3 ->
  `LEVEL 14`, 14.7 -> `LEVEL 14＋`); for the levels whose `+` filter is unused
  (1 to 6) it stays on the whole level.
- Needs a loader with the mid-hook register fix (2026-09-30 or later):
  moving the following categories relies on writing `ebx`.

## Build and test

```
cmake -B build -G "Visual Studio 17 2022" -A Win32
cmake --build build --config Release
build\Release\leveldecimal_sites_test.exe     # checks on real 2.47 / 2.50 bytes
```

`tests/real_bytes.h` is generated from the two executables.

## Live results

2.50, 2026-10-01: works. The category appears right of LEVEL and the
following categories are all there; the level buttons step one decimal,
empty decimals skipped, across whole levels (13.9 <-> 14.0, 14.9 <-> 15.0);
its header reads `LEVEL 14.3`; the LEVEL category follows (`14` / `14+`).

2.47, 2026-10-02: works (tested by the user; the screen's offsets differ
there and are read from the code). First run there stopped at 15.1 with the
"level +" button off - the game's last filter for that setup - although the
data has charts up to 15.7: fixed the same day (step done by the mod, lit
buttons), confirmed live.

Dead end, for the record: `SrNumberCast::setNumber` and the level-number
function of the category header object (`number = range / 100`, `+` flag)
are not used by this screen's headers - hooks there never fire.
