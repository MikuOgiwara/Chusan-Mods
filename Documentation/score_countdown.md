# score_countdown

The SCORE at the top of the play screen starts at the maximum (1 010 000) and
goes down with every point you lose, instead of counting up from 0.

## How to use it

Nothing to do: it works as soon as the DLL is in `bin\mods`. Only the SCORE of
the board at the top changes; the rest of the screen stays as it is.

## Settings (optional)

Close the game, open `bin\mods\modLoaderConfig.ini` with Notepad, find
`[score_countdown]`, change the number, save, start the game.

| key | default | what it does |
|---|---|---|
| `enabled` | 1 | `0` = the mod does nothing |
