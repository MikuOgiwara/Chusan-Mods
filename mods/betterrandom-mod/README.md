# betterrandom-mod

Song select: a **random tile at the end of every category**. Deciding on it
starts a random song **of that category only** (the game's own random
category draws from all the genres).

Built with the SDK only (`scan_pattern`, `read_memory`, `write_memory`,
`install_mid_hook`, `get_config_int`, `log`); nothing is hardcoded.

## Settings

`mods\modLoaderConfig.ini`, section `[betterrandom_mod]` (written on first
launch, read when the game starts):

| key | default | effect |
|---|---|---|
| `enabled` | `1` | `0` = the mod does nothing |
| `trace` | `0` | `1` = logs how many tiles were added and each random tile decided |
| `custom_tile` | `1` | `1` = the tiles have their own frame, the WORLD'S END rainbow with "RANDOM" instead of the difficulty name (two game files are patched on the fly, see below), `0` = they have the look of `tile_difficulty` |
| `tile_difficulty` | `5` | difficulty given to the tiles, and their look when `custom_tile` is off or could not be applied: `0` BASIC, `1` ADVANCED, `2` EXPERT, `3` MASTER, `4` ULTIMA, `5` WORLD'S END. Any other value is refused by the game: the tiles are then made with the first difficulty (one log line) |
| `lock_tile_difficulty` | `1` | `1` = the difficulty buttons do not change the tiles' difficulty (the game's own random category is not affected), `0` = they follow the buttons |
| `categories` | `4,7,8,12` | which categories get a tile, by category type: `4` song folders (genre / version / name), `7` LEVEL, `8` WORLD'S END, `12` ULTIMA. Remove a number to leave that kind of category without a tile |

## How it works

What the game does (2.50):

- A song tile is an *entry* of a category; its category type byte says what
  kind of tile it is. The random category (type 0) holds one entry: type 0,
  a placeholder music, the "placeholder" flag.
- Deciding on an entry of type 0 calls the random draw: for every category
  of **type 4** (the genres) it collects the songs playable at the tile's
  difficulty, picks one with the game's random generator, rebuilds the random
  category with that song, then continues as if that song had been decided.

What the mod does:

1. **Tiles.** After the game has rebuilt the whole category list (hook after
   its last category builder), it appends an entry of type 0 (placeholder
   music, placeholder flag) to every category whose type is in `categories`
   (song folders, LEVEL, WORLD'S END, ULTIMA by default), made with the game's own functions (constructor, init,
   placeholder flag, `category.add`, destructor - taken from the code that
   adds the placeholder of an empty LEVEL category). Courses, favourites and
   the other special categories get none. Song folders only show the entries
   of their own type, unless an entry has its "always shown" flag: the tile
   has it. The LEVEL category is rebuilt on its own when the level changes: a
   hook at the end of its builder puts the tile back.
2. **Draw.** Hook on "a song was decided", before the game looks at the
   cursor entry. When that entry is of type 0 and the category on screen is a
   song folder or a LEVEL category, the mod walks the category's entries with
   the game's `entryAt`, keeps the ones of the category's own type (the
   songs, each with its own difficulty), draws one, and assigns it to the
   cursor entry with the two calls the game itself uses after its own draw
   (`entry.assign`, `entry.refresh`). The game then goes on as if that song
   had been decided. On the game's random category the mod does nothing.

3. **Kept last.** The game sorts a category with one function
   (`sortEntries(begin, end, &compare)`, level / name / score... depending on
   the sort mode). Hook at its entry: when the last entry of the range is the
   mod's tile, the `end` argument is moved one entry earlier, so the tile
   stays out of every sort and remains the last tile.

4. **Back on the tile.** When song select comes back, the game looks for the
   last selection (the drawn song) and gets a category index and an entry
   index. Hook right after that search: after a tile was decided, the two
   results become the tile's category and the tile's index (the last entry),
   so the cursor returns where the player was, on the random tile.

5. **Difficulty.** The draw takes each song with its own difficulty, so the
   tile's difficulty means nothing: it gets `tile_difficulty` when it is
   made. It has to be a real one: the game's `category.add` checks the
   entry (music, difficulty, type in range) and does not add it otherwise -
   tested live with 255, the tiles were simply not there. The game changes difficulties with a family of setters (6) that
   refuse a value which is not a difficulty; hook at their entry: on one of
   the mod's tiles the pointer to the wanted difficulty is replaced by one to
   such a value, so the tile keeps its own.

6. **Level buttons.** The level / difficulty buttons move the level when the
   cursor entry is of type 7 (a song of a LEVEL category), the difficulty
   otherwise - so on a tile they changed the difficulty. Hook before that
   test: on a tile of a LEVEL category, the cursor entry (a copy of the tile)
   is shown to the game as type 7, so the buttons do what they do on the
   category's songs (with leveldecimal-mod: one decimal). When the level
   changes the game reloads the cursor from the category; when it cannot
   change, the mod puts the copy's type back the next time it runs.

7. **Look.** A tile's frame, its difficulty name and, for WORLD'S END, the
   "no effect on RATING" line are **one image** per difficulty: 6 crops of
   the atlas `CHU_UI_Common_select_box_00.dds`, shown by the cast
   `C_music_box_base_00` of the layout `CHU_UI_Select_00_v10.srd`, whose
   pattern is the difficulty. The mod gives its tiles a seventh image:
   - **atlas**: in an unused area of the atlas, checked to be empty, the mod
     copies the compressed blocks of the game's WORLD'S END frame as they are
     (same alignment, no recompression), then replaces the 14 block rows of
     the name with its own (texts erased, "RANDOM" written,
     re-encoded to DXT5 - `src/tile_art.inc`);
   - **layout**: one more crop of that atlas and one more pattern on that
     cast (`src/layout.h`: the `.srd` is a chain of tagged chunks; a crop
     entry and a pattern entry are appended, 4 counts and 2 chunk sizes
     updated);
   - both are done on the game's own files when it opens them, through
     `register_asset_resolver`; the patched copies go to
     `mods\betterrandom_cache\` and the game loads those;
   - hook where the tile sets the frame cast's pattern: the mod's tiles take
     pattern 6, once both files were patched. If anything is refused (other
     atlas size, area not empty, layout not recognised), the tiles keep the
     look of `tile_difficulty` and the log says why.
   Real tiles are not affected: their patterns and crops are unchanged.

Everything is read from the game's code (`src/sites.h`); the screen's
offsets differ between 2.47 and 2.50.

## Known limits / to check live


- Categories rebuilt on their own, other than LEVEL, lose their tile until
  the next full rebuild.
- Calls game functions by pointer (the SDK has no helper for it).
- Only one asset resolver can redirect a file: a mod that also replaces
  `CHU_UI_Select_00_v10.srd` (a translation) and is loaded first wins, and
  the tiles then keep the look of `tile_difficulty`.

First version (2026-10-01, replaced): the tile was attached to the game's
random category and the game's own draw was limited to one category by
faking the category types it tests. The limit worked, but that draw takes
one difficulty for all songs - the tile's, BASIC - so a LEVEL 10 category
gave the BASIC chart of one of its songs; and the tile was hidden in the
song folders (type filter) while showing in the courses.

## Build and test

```
cmake -B build -G "Visual Studio 17 2022" -A Win32
cmake --build build --config Release
build\Release\betterrandom_sites_test.exe     # checks on real 2.47 / 2.50 bytes
build\Release\betterrandom_layout_test.exe    # layout / atlas patch on the real game files
```

`tests/real_bytes.h` is generated from the two executables.

## Live results

2.50, 2026-10-01: works. Tiles at the end of the song folders, LEVEL
categories (also leveldecimal-mod's), WORLD'S END and ULTIMA, kept last
whatever the sort; the draw gives a chart of the category with its own
difficulty; back returns to the tile; the difficulty buttons leave the tiles
alone and, on a tile of a LEVEL category, move the level. The tiles show the
RANDOM frame: the game loads the patched layout and atlas without trouble,
real WORLD'S END tiles are unchanged.

Found on the way: a tile made with a difficulty that is not one of the game's
is refused by `category.add` (no tile at all); the game probes several
folders for a file, so a resolver must wait for the path that exists; a
whole-frame DXT5 re-encode looked blocky, hence the block copy.

2.47, 2026-10-02: works (tested by the user) with the build of 2026-10-01
17:46: tiles in the song folders and LEVEL categories, draw, back on the
tile, locked difficulty, level buttons. The current build (WORLD'S END / ULTIMA tiles, RANDOM frame) was then run
there too: fine.
