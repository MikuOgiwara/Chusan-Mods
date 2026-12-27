# prefetch_mod

Faster cold start: the files the game opens at start are read ahead of it, in
parallel, so the game finds them already in the Windows file cache.

## How to use it

Nothing to do: it works as soon as the DLL is in `bin\mods`.

- The **first start** with the mod only records the files the game opens, in
  `bin\mods\prefetch.lst`. The gain comes from the next starts.
- The list completes itself at every start. To start over (after a big game
  update for example), close the game and delete `prefetch.lst`.
- The gain is biggest on a hard drive, or right after Windows started. If the
  game files are already in the cache, there is nothing to win.

## Settings (optional)

Close the game, open `bin\mods\modLoaderConfig.ini` with Notepad, find
`[prefetch_mod]`, change a number, save, start the game.

| key | default | what it does |
|---|---|---|
| `threads` | 16 | files read at the same time. Lower it (`4`) on a hard drive if the start gets slower |
| `prefetch_dds` | 1 | `1` = textures (`.dds`) are read ahead too. `0` = skip them |
| `low_io_priority` | 1 | `1` = the read-ahead gives way to the game's own reads. `0` = normal priority |

## Good to know

- Sound and movie files are never read ahead (they are big and read while
  playing).
- To remove the mod, delete `prefetch_mod.dll` (and `prefetch.lst`).
