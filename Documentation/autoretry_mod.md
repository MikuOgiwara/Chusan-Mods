# autoretry_mod

When a skill or the **track skip** setting ends your track, the track
**restarts by itself** instead of going to FAILED and the result screen.

## How to use it

Nothing to do: it works as soon as the DLL is in `bin\mods`.

A track you keep failing restarts again and again. To stop, leave the track
with **quick_retry** (F4 to end it, F6 to go back to song select), or set a
limit (see `max_restarts` below).

It works alongside quick_retry; the two do not get in each other's way.

## Settings (optional)

Close the game, open `bin\mods\modLoaderConfig.ini` with Notepad, find
`[autoretry_mod]`, change a number, save, start the game.

| key | default | what it does |
|---|---|---|
| `enabled` | 1 | `0` = the mod does nothing |
| `fast` | 1 | `1` = the restart skips the intro waits, `0` = the full intro |
| `max_restarts` | 0 | how many restarts are allowed for one track, then it ends as usual. `0` = no limit |
| `trace` | 0 | leave at 0 (for bug reports only) |

## Good to know

Any skill that ends the track restarts it, not only the track skip setting:
the game uses the same flag for both.
