# betterrandom_mod

A RANDOM tile at the end of every category, that picks a random chart **in
that category only**.

## How to use it

At song select, go to the end of a song folder, LEVEL, WORLD'S END or ULTIMA
category: the last tile is **RANDOM**. Decide on it and a random chart of that
category starts. Back returns to the tile.

Nothing to install or set up: it works as soon as the DLL is in `bin\mods`.

## Settings (optional)

Close the game, open `bin\mods\modLoaderConfig.ini` with Notepad, find
`[betterrandom_mod]`, change a number, save, start the game.

| key | default | what it does |
|---|---|---|
| `enabled` | 1 | `0` = the mod does nothing |
| `categories` | 4,7,8,12 | which categories get a tile: `4` song folders, `7` LEVEL, `8` WORLD'S END, `12` ULTIMA. Remove a number to remove its tile |
| `custom_tile` | 1 | `1` = the tile has its own rainbow "RANDOM" frame, `0` = it uses the frame of `tile_difficulty` |
| `tile_difficulty` | 5 | frame used when `custom_tile=0`: `0` BASIC ... `5` WORLD'S END |
| `lock_tile_difficulty` | 1 | `1` = the difficulty buttons do not change the tile |
| `trace` | 0 | leave at 0 (for bug reports only) |

## Good to know

- With `custom_tile=1`, the mod writes two modified copies of game files in
  `bin\mods\betterrandom_cache`. The game's own files are not touched.
- The background behind the word "RANDOM" is slightly blurry.
- To remove the mod, delete `betterrandom_mod.dll`.
