# leveldecimal_mod

A second LEVEL category at song select, sorted by the exact chart constant
(for example `LEVEL 14.5`).

## How to use it

At song select, look to the **right of the LEVEL category**: there is a second
category showing one constant, like `LEVEL 14.5`.

- On it, the level buttons move **one decimal at a time** (decimals with no
  chart are skipped).
- The normal LEVEL category follows the same level.

Nothing to install or set up: it works as soon as the DLL is in `bin\mods`.

## Settings (optional)

Close the game, open `bin\mods\modLoaderConfig.ini` with Notepad, find
`[leveldecimal_mod]`, change a number, save, start the game.

| key | default | what it does |
|---|---|---|
| `enabled` | 1 | `0` = the mod does nothing |
| `header` | 1 | `1` = the category is named with its decimal, `0` = it keeps the game's name |
| `trace` | 0 | leave at 0 (for bug reports only) |

## Good to know

Both level buttons stay lit on this category, also at the first and last
decimal, where pressing does nothing.
