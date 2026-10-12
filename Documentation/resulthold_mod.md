# resulthold_mod

The score screen stays longer, so you have time to take a picture.

## How to use it

Nothing to do: it works as soon as the DLL is in `bin\mods`. After a track,
the score screen waits for you (60 seconds by default, the game waits 15)
before leaving by itself. The two buttons of the screen work as usual: press
"next" whenever you want to leave.

## Settings (optional)

Close the game, open `bin\mods\modLoaderConfig.ini` with Notepad, find
`[resulthold_mod]`, change a number, save, start the game.

| key | default | what it does |
|---|---|---|
| `enabled` | 1 | `0` = the mod does nothing |
| `hold_seconds` | 60 | how many seconds the screen waits. `0` = no limit. A value under 15 is the same as 15 |
