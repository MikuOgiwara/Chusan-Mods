# freedom-mod

"Freedom mode" as in maimai: a credit is not limited to 3 tracks (99 here),
and it ends on demand from song select. Dans and online battle can be played
at any point of the credit and bring you back to song select.

## Use

Config `mods\modLoaderConfig.ini`, section `[freedom_mod]` (a credit is
always 99 tracks, the game's hard cap of 9 is lifted - not a setting):

| key | default | effect |
|---|---|---|
| `dan` | 1 | dans (courses) at any point of the credit, back to song select after; `0` = game behaviour |
| `battle` | 1 | online battle (全国対戦) at any point of the credit, back to song select after; `0` = game behaviour |
| `end_key` | 118 | virtual-key code of the key that ends the credit at song select (118 = F7); `0` = no key, card only |
| `track_digit_gap` | 4 | track 10 and up: space added between the two digits of the track number (the game's label was made for 1 to 4, its digits touch); `0` = game behaviour |

- **Leaving the credit**: present a card to the reader (any reader the game
  sees) at **song select**, after at least one track was played. The credit
  ends through the game's own flow (total result, user box, save, logout).
  The `end_key` key (F7 by default, game window focused) does the same. Ignored, with the
  reason in the log, before any track was played or anywhere but song select.
- The reader is scanned only while leaving would be accepted (song list on
  screen, >= 1 track, not already leaving) and released as soon as it is not.
  `quick_retry` scans it only during a track: no conflict (checked on a
  cabinet).
- **Dan / online battle**: available even after other tracks; when it is over
  (dan cleared or failed, the battle's 4 rounds) the credit continues at song
  select, track counter included.

Logs: `mods\mod_loader.log` (`[freedom_mod]` lines, every `Play -> state N`),
faults: `mods\freedom_mod_crash.log` (unhandled exceptions only).

## How it works

Nothing version-specific is stored: every offset, vtable slot, state number
and hook site is read from the game's own code at load (`src/derive.h`,
unit-tested against the real bytes of 2.47 and 2.50 in `tests/real_bytes.h`;
every signature is unique on both). A shape that is not recognised disables
only the feature that needs it, with the reason in the log.

- **99 tracks**: two byte patches (track count `mov eax,3`, hard cap
  `cmova`), original bytes verified, both-or-none, restored on unload.
- **Play**: `projGame::Play` by RTTI; its state machine layout (state field,
  requested-next-state field, initFunc and tick slots) comes from its tick,
  the one vtable slot with the `earth::StateMachine::tick` shape. Mid-hooks on
  initFunc (state tracking, track count) and tick (game thread: all actions).
- **Leaving from song select** replays what a player's confirm does, so the
  game runs its own ending:
  1. mid-hook on the song list's "song decided" getter call: write that byte
     in the list's Impl (the hook firing each frame = "at song select");
  2. mid-hook on the confirm menu's "has an answer" getter call: write the
     menu's "start" answer and its has-answer byte;
  3. when Play then asks for PlayMusic, ask for 13 (PlayTotalResult) instead,
     and do what the skipped PlayMusic does to the song-select object: stop
     the preview for good and reset the object (jacket gone). The object is
     PlaySelect's one field whose vtable is `projView::PlaySelectObject`.
  8 s safety net: go to 13 anyway, logging the step it was waiting for.
- **Card**: `chusan/aime.h`, the login screen's sequence (start the scan, watch
  only the login flag each frame, stop the scan when leaving song select).
- **Dan / online battle** ("sessions"): the game allows them only when the
  credit's played count is 0 (`played >= 1 -> reason 5` in each entry check),
  indexes their tracks by that count (a battle starts matching only at 0),
  and ends the credit when they are over. The mod turns each check's `jb`
  into `jmp` (restored on unload); when Play enters course select / battle in
  that mode it saves the count and sets it to 0; when, from a session result,
  the game asks for the credit end, it asks for "next play" (0) instead, puts
  the mode back to normal and the count to saved + session tracks. Leaving
  course select without starting puts the count back.
- Never calls or hooks the state machine's terminate (slot 6): 5 bytes from
  initFunc's thunk, and a direct call corrupts the heap at the next credit.

Still assumed (game enum values, not memory layout, same on 2.47 and 2.50):
Play state 12 = PlayMusicResult (counts a track), 13 = PlayTotalResult, 0 =
next play.

## Build and test

```
cmake -B build -G "Visual Studio 17 2022" -A Win32
cmake --build build --config Release
build\Release\freedom_logic_test.exe     # decision logic
build\Release\freedom_derive_test.exe    # parsers on real 2.47/2.50 bytes
```

Copy `build/Release/freedom_mod.dll` into the game's `mods\` folder (game
closed).

`tests/real_bytes.h` is generated from the two executables (disassembly +
signature scan); regenerate it when a new build must be supported, then fix
whatever parser fails.

## Live results (2026-09-29)

- 99 tracks past the old cap of 9: OK.
- Leaving from song select (F7 and card): OK, jacket and preview gone, save and
  logout normal; card on a real cabinet alongside `quick_retry`: OK.
- Dan after other tracks, back to song select after it: OK.
- Online battle after other tracks, back to song select after it: OK.
- 2.47: tested live by the user on 2026-09-29, everything works (same DLL as
  2.50, no rebuild).
