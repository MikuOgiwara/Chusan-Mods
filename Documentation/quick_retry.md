# quick_retry

Restart a track, end it, or go back to song select, with a key or with your
**card**, without waiting for the end of the song.

It only works **while the track is playing** (not during loading, the intro
or the end animation).

## Three actions

| action | what happens |
|---|---|
| **retry** | the track restarts (about 8 seconds of loading) |
| **end the track** | the track stops and you go to the result screen |
| **song select** | the track is cancelled and you go back to song select |

## With the keyboard

| to do this | press |
|---|---|
| retry | **F5** |
| end the track | **F4** |
| song select | **F6** |

The keys only work when the game window has the focus.

## With the card and the slider

On a controller you do not need the keyboard: **present your card on the
reader** during a track. What the card does depends on the **slider cells you
are touching at that moment**.

### The cells

The slider has 32 cells, numbered 1 to 32 from left to right, in two rows:
the odd numbers are the **top row**, the even numbers the **bottom row**.

```
 top     1   3   5   7  ...  25  27  29  31
 bottom  2   4   6   8  ...  26  28  30  32
        left end                    right end
```
Can be different for your controller, Please try it before asking for support.

### The shortcuts

| you touch... | and present the card | result |
|---|---|---|
| nothing | | **retry** |
| the 2 top cells at the **far left** (cells 1 and 3) | | **end the track** |
| the 2 top cells at the **far right** (cells 29 and 31) | | **song select** |

How to do it: put your finger(s) on the two cells, keep them there, and
present the card with your other hand.

### The logic

1. During a track, the mod watches the card reader.
2. When a card is presented, it looks at which cells you are touching.
3. If you touch **exactly** the two cells of a shortcut, it does that
   shortcut's action.
4. In every other case (no cell, a different cell, or a third cell touched
   too), the card does its normal action: a retry, unless you changed
   `card_action`.

So a hand resting on the slider by accident never triggers a shortcut: it has
to be exactly the two cells.

A card left on the reader does not retry again and again. Lift it, then
present it again.

## Settings (optional)

Close the game, open `bin\mods\modLoaderConfig.ini` with Notepad, find
`[quick_retry]`, change a number, save, start the game.

| key | default | what it does |
|---|---|---|
| `enabled` | 1 | `0` = the mod does nothing |
| `retry_key` | 116 | key to retry (`0` = no key). 116 is F5 |
| `death_key` | 115 | key to end the track. 115 is F4 |
| `select_key` | 117 | key to go back to song select. 117 is F6 |
| `card_action` | 0 | what the card does when you touch no shortcut cell: `0` retry, `1` end the track, `2` song select |
| `select_cells` | 29,31 | the two cells to touch with the card for song select |
| `death_cells` | 1,3 | the two cells to touch with the card to end the track |
| `card_source` | 0 | where the card comes from, see below |
| `fast_retry` | 1 | `1` = quick restart (about 8 seconds), `0` = full reload (about 12 seconds) |
| `debug` | 0 | leave at 0. `1` writes a lot of lines in the log and makes the game stutter: for bug reports only |

The keys are Windows virtual-key codes (search that name for the full list).
F7 (118) is used by freedom_mod (its `end_key`) and F9 (120) by score_upload:
pick other keys.

### Changing the shortcuts

- Any cells from 1 to 32 work: for example `death_cells=2,4` uses the two
  bottom cells at the far left. Write the two numbers separated by a comma.
- Do not use the same cells for both shortcuts.
- To find the number of a cell on your controller, set `debug=1`, start the
  game, touch the cell during a track, close the game and read the lines
  `slider diag: cells held:` in `bin\mods\latest.log`. Put `debug` back to 0
  afterwards.
- With `card_action=1` the card alone ends the track, with `card_action=2` it
  goes back to song select.

### `card_source`: which reader

| value | meaning |
|---|---|
| `0` | automatic (recommended) |
| `1` | only the segatools scan key (`[aime] scan` in `segatools.ini`, Enter by default) |
| `2` | only the real reader |

With an emulated reader the card is the segatools key. With a real Aime
reader, its LED may blink during tracks: this is normal.

## If something looks wrong

| what happens | what to do |
|---|---|
| the card does nothing | try `card_source=1` (emulated reader) or `card_source=2` (real reader) |
| the shortcut gives a retry instead | exactly the two cells must be touched: check the numbers, and that no third cell is touched |
| the restart is too slow | make sure `fast_retry=1` |
| it does nothing after a skill or the track skip ended the track | normal: once the game has ended the track, a retry is ignored (autoretry_mod handles that case) |

## Good to know

- Going back to song select does not count the track as played and does not
  send its score.
