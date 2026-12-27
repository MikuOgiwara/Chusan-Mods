# freedom_mod

Freedom mode: one credit is always 99 tracks, and you decide when to stop.

## What changes

- **99 tracks per credit.**
- You can **leave from song select** whenever you want.
- **Dans** and **online battle** can be played at any point of the credit.
  When they are over, you come back to song select and the credit goes on.

## How to end your credit

At song select (after at least one track), do one of these:

- **present your card**, or
- press **F7** (or the key you set with `end_key`, see below).

Nothing to install or set up: it works as soon as the DLL is in `bin\mods`.

## Settings (optional)

Close the game, open `bin\mods\modLoaderConfig.ini` with Notepad, find
`[freedom_mod]`, change a number, save, start the game.

| key | default | what it does |
|---|---|---|
| `dan` | 1 | `1` = dans at any point of the credit, then back to song select. `0` = as the game does |
| `battle` | 1 | `1` = online battle at any point of the credit, then back to song select. `0` = as the game does |
| `end_key` | 118 | key that ends the credit at song select. `118` is F7, `0` = no key (card only) |
| `track_digit_gap` | 4 | from track 10 on, space added between the two digits of the track number (the game's label was made for tracks 1 to 4, so its digits touch). `0` = as the game does |

The key is a Windows virtual-key code, a number (search that name for the full
list; F8 is 119, F10 is 121). Do not pick a key another mod already uses:
F4, F5, F6 (quick_retry) or F9 (score_upload).

## Good to know

- Do not turn on the track count options of **patcher**
  (`maximum_tracks_numeric`, `unlimited_max_tracks`): this mod already sets
  the number of tracks.
- To remove the mod, delete `freedom_mod.dll`.
