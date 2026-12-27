# autoretry-mod

When a skill or the **track skip** setting ends a track (the grade asked for
can no longer be reached), the track **restarts by itself** instead of going
to FAILED and the result screen.

Its own DLL: only players who want this install it. It does not need
quick_retry, and it does not get in its way: quick death and back to song
select leave the track through another state, the mod never sees them.

Built with the SDK only (`scan_pattern`, `read_memory`, `write_memory`,
`install_mid_hook`, `resolve_class_vtable`, `get_config_int`, `log`);
nothing is hardcoded.

## Settings

`mods\modLoaderConfig.ini`, section `[autoretry_mod]` (written on first
launch, read when the game starts):

| key | default | effect |
|---|---|---|
| `enabled` | `1` | `0` = the mod does nothing |
| `fast` | `1` | `1` = the restart skips the intro waits (the game's own restart path), `0` = full intro |
| `max_restarts` | `0` | restarts allowed per track, then the track ends as usual. `0` = no limit |
| `trace` | `0` | `1` = logs the ends left to the game and the skipped intro |

With no limit, a track the player keeps failing restarts for ever: leave it
with quick_retry's quick death / back to song select, or set `max_restarts`.

## How it works

What the game does: the update of PlayMusic's "playing" state runs the
judgement, then asks `trackEnded(playData)`:

- every note was judged -> the normal end;
- in the modes that end on their life (course...), the life is out;
- otherwise a flag, set by the judgement when one of the track's end
  conditions fired: a skill that ends the track, or the track skip.

When it says yes, the state machine is sent to the end sequence (FAILED
animation, teardown, result).

What the mod does:

1. **Catch the end before the game sees it.** Hook in that update, after the
   judgement and before `trackEnded`. When the flag is set - and it is not a
   normal end, not a life mode, not versus, not a synchronised end - the mod
   clears the flag, so the game's test answers "still playing" and nothing
   of the end sequence starts, and writes the start state (0) as the state
   machine's requested state. The machine then leaves the playing state and
   re-enters the track with its own transition (exit of the playing state,
   entry of state 0, which resets the score, the counters, the audio and the
   chart clock).
2. **Fast restart.** After state 0 the game goes to its intro waits (state
   1). Hook at the entry of the state machine's "enter the state"
   dispatcher: when the state about to be entered is 1 right after one of
   the mod's restarts, it is replaced by 6, the game's own restart path,
   which skips the waits.

Restarting from inside the end sequence was tried in quick_retry and left
FAILED on screen; here the end sequence never starts.

Everything is read from the game's code (`src/sites.h`): the update and its
hook point by signature, `trackEnded` and its helpers from the calls of that
update, the flag and mode offsets from `trackEnded`, the state machine's
`state` / `next` fields and its "enter the state" slot from the vtable slot
that applies a transition (found by its shape among the slots of
`projGame::PlayMusic`). The state ids 0, 1 and 6 are the game's.

## Known limits

- Not run on 2.47 yet (signatures checked on its bytes only).
- Any skill that ends the track restarts it, not only the track skip: the
  game uses one flag for both.
- The track counts once (nothing is committed before the result).

## Build and test

```
cmake -B build -G "Visual Studio 17 2022" -A Win32
cmake --build build --config Release
build\Release\autoretry_sites_test.exe     # checks on real 2.47 / 2.50 bytes
```

`tests/real_bytes.h` is generated from the two executables.

## Live results

2.50, 2026-10-03: works (tested by the user). Two track skips in a row
restarted the track (`restarting it (restart 1)`, `(restart 2)`, 10 s
apart), no FAILED, no end animation.

