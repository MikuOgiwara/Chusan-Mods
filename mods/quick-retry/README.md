# quick_retry

CHUNITHM mod (mod loader V2): during a song, **restart** it, **give up**
(result screen) or **go back to song select**, from the keyboard or with
your Aime card.

Validated on CHUNITHM MATE 2.50. No hardcoded address: everything is found
at startup (RTTI names, loader recipes, verified byte signatures), so the mod
follows game updates as long as those anchors exist (also checked on 2.47).

## Controls

| Keyboard | Card | Action |
|---|---|---|
| **F5** | card alone | **quick retry**: the song restarts (~7.6 s load) |
| **F4** | card + 2 **top-left** slider cells | **quick death**: ends the song, result screen |
| **F6** | card + 2 **top-right** slider cells | **back to song select**: the song is cancelled |

Actions only work **while playing** (not during loading, the intro or the
end animation). Once a skill or a track skip has ended the song, a retry is
ignored: the song goes to its result with its real score.

For card + slider combos, **exactly** those two cells must be held: if a
third one is touched, the card does its normal action.

## Installation

1. Requires **mod loader V2** with the Aime recipes (`struct_version` 104 or
   higher).
2. Copy `quick_retry.dll` into the game's `mods\` folder.
3. Start the game once: a `[quick_retry]` section is added to
   `mods\modLoaderConfig.ini`.

Building from source (Visual Studio 2022, 32-bit is mandatory):

```
cmake -B build -G "Visual Studio 17 2022" -A Win32
cmake --build build --config Release
```

## Configuration

`[quick_retry]` section of `mods\modLoaderConfig.ini`:

| Key | Default | Meaning |
|---|---|---|
| `enabled` | `1` | `0` disables the mod |
| `retry_key` | `116` (F5) | quick retry key, as a Windows virtual-key code (`0` = none) |
| `death_key` | `115` (F4) | quick death key |
| `select_key` | `117` (F6) | back-to-song-select key |
| `card_source` | `0` | where the card comes from: `0` auto (the segatools key when segatools emulates the reader, else the reader), `1` segatools key only, `2` reader only |
| `card_action` | `0` | what the card alone does: `0` retry, `1` death, `2` song select |
| `select_cells` | `29,31` | cells to hold with the card for song select |
| `death_cells` | `1,3` | cells to hold with the card for quick death |
| `fast_retry` | `1` | `1` = fast retry (~7.6 s), `0` = full reload (~12 s) |
| `debug` | `0` | `1` = verbose log (held slider cells, reader activity) |

Keys left over from an older version in this section are no longer read and
can be deleted.

### Slider cell numbers

The 32 cells are numbered **1 to 32**, alternating top and bottom (odd = top,
even = bottom). To check on a cabinet: set `debug=1`, hold the cells you
want, and read the `slider diag: cells held: …` lines in
`mods\mod_loader.log`.

### The card

- **segatools key** (`card_source` `1`, and what `0` picks when segatools
  emulates the reader with a key): the `[aime] scan` key of `segatools.ini`
  (Enter by default). Nothing is asked of the reader during songs.
- **Reader through the game** (`card_source` `2`, and what `0` picks
  otherwise: real Aime reader, `aimeio` DLL): the mod starts the read itself,
  the way the login screen does; the reader LED blinking during songs is
  expected. On an emulated reader this causes stutters during songs (tester
  report, 2026-10-03), hence the key there.
- A card left on the reader does not retry in a loop: lift it to re-arm.

Keys only count while the game window has the focus.

## Troubleshooting

| In `mods\mod_loader.log` | Cause / fix |
|---|---|
| `this loader predates resolve_class_vtable…` | loader too old: update `mod_loader.dll` |
| `card reader: recipe "aime_begin_scan" unresolved` | stale recipe cache: delete `mods\mod_loader_recipes.cache` (it is rebuilt) |
| `card: custom aimeio DLL - … no card key` and the card does nothing | same cause as above: the reader path is disabled |
| `… pressed but PlayMusic is in state …, not 15 (playing) - ignored` | pressed during loading or the end of the song: expected |

## Known limitations

- Going back to song select may still count the song in the credit (not
  verified).
- No retry once a skill / track skip has ended the song. Two ways were
  tried (2026-10-02) and both are in the code, off (`defer_during_fail`):
  restarting after the game's teardown state ends at once with a score of 0
  (tester report); restarting in place of the teardown state does replay the
  song, but FAILED stays on screen and the next end has no animation. A real
  fix needs the game's full unload / reload of the song.
- `debug=1` writes up to ~90 log lines per second during a song and costs
  frames: for diagnosis only.
