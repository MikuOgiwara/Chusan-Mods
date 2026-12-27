# resulthold-mod

Gives the player time to take a picture of the **score screen** of the
result: the screen's own timeout goes from 15 s to `hold_seconds`.

Nothing else changes: the two buttons of the screen stay lit and work as
usual, the player leaves with "next" whenever he wants.

Built with the SDK only (`scan_pattern`, `read_memory`, `apply_patch`,
`get_config_int`, `log`, and the header `chusan/code.h`); nothing is
hardcoded.

## Settings

`mods\modLoaderConfig.ini`, section `[resulthold_mod]` (written on first
launch, read when the game starts):

| key | default | effect |
|---|---|---|
| `enabled` | `1` | `0` = the mod does nothing |
| `hold_seconds` | `60` | how long the score screen waits for the player before leaving by itself. `0` = no limit (a day). Never shorter than the game's own 15 s |

## How it works

The score screen (`projView::PlayMusicResultScoreObject::Impl`) runs its
steps with a sequencer: the counting animations, then a wait step where the
buttons are usable. When it enters that step the game gives it a timeout:

```
push 6; mov ecx,edi; call setStep
push 15000; mov ecx,edi; call setWait
```

The same pair exists a second time, for a player who skipped the counting.
The mod finds both by signature, checks the value is the game's 15 000 ms,
and writes its own value in the two `push` operands (`apply_patch`, verified
bytes).

No hook, nothing running during the game.

## First version (replaced the same day)

It let the game's timeout run, then held the result's state machine in place
until the slider was touched. It worked, but by then the game had already
turned its two buttons off: the screen showed them greyed, and the player had
to know he could touch anywhere. Lengthening the timeout itself keeps the
screen exactly as the game shows it.

## Known limits / to check live

- **This version is not run in game yet.**
- The credit / session timers during a long wait are not checked.
- The patch stays until the game is closed (no undo).

## Build and test

```
cmake -B build -G "Visual Studio 17 2022" -A Win32
cmake --build build --config Release
build\Release\resulthold_sites_test.exe     # checks on real 2.47 / 2.50 bytes
```

`tests/real_bytes.h` is generated from the two executables.
