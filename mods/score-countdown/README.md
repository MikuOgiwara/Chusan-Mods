# Score Countdown

The SCORE of the board at the top of the play screen starts at the maximum
(1 010 000) and goes down with every point lost, instead of counting up. The
rest of the screen is untouched.

## How it works

- The game already computes "maximum minus points lost" for one of its score
  display options. The mod reads from that code where the points-lost counter
  lives (tracker offset, getter offset, the maximum), nothing is hardcoded.
- The board refresh hands the current score to a setter; the mod replaces that
  argument with maximum minus points lost, only for that call.
- If a code shape is not recognised the mod logs why and stays off. Signatures
  are unique on 2.47, 2.50 and 2.55.

## Config (`mods\modLoaderConfig.ini`, section `score_countdown`)

| key | default | |
|---|---|---|
| `enabled` | 1 | 0 turns the mod off |

## Building

See the header of `CMakeLists.txt`.
