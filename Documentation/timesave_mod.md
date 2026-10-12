# timesave_mod

Skips the screens that only make you wait.

## What changes (all on by default)

- On the attract screen, no waiting on the warning and logo pages: the card is
  accepted sooner.
- The "do not hit the pad / keep your head away" screen after the card is
  shorter.

Nothing to install or set up: it works as soon as the DLL is in `bin\mods`.

## Settings (optional)

Close the game, open `bin\mods\modLoaderConfig.ini` with Notepad, find
`[timesave_mod]`, change a number, save, start the game.

| key | default | what it does |
|---|---|---|
| `skip_attract_intro` | 1 | `1` = no waiting on the warning and logo pages of the attract screen |
| `skip_attention` | 1 | `1` = shorter "do not hit the pad" screen |
| `attention_ms` | 0 | time left on each page of that screen, in milliseconds, 1000 = 1 second (the game uses 4000 then 3000) |
| `ticket` | -1 | ticket screen, see below |
| `skip_map_result` | 0 | map progress screen after the result, see below |
| `trace_result` | 0 | leave at 0 (for bug reports only) |

### `ticket`

| value | what happens |
|---|---|
| `-1` | as usual |
| `0` | always "no ticket" |
| a ticket number (e.g. `2070` = map x5 premium) | that ticket is picked automatically |

A paid ticket is bought **without the confirm dialog**: use this only on free
play cabinets.

### `skip_map_result`

| value | what happens |
|---|---|
| `0` | as usual |
| `1` | the map progress screen is never shown. Your progress and unlocks are still saved; only the animations are not played |
| `2` | the screen is shown and SKIP is pressed for you. **Not tested, avoid** |
