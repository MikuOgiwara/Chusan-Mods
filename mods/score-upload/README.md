# score-upload — upload each track right after it ends

Each finished track is uploaded to the server a few
seconds after it ends instead of only at credit end. The game's own
credit-end save still runs afterwards (rewards, cosmetics, profile) and the
mod strips the tracks it already sent from that request, so nothing is
duplicated.

Not tested: a real SEGA server, and any build other than 2.50. Layout
detection for 2.47 is implemented and statically checked against the 2.47
executable, but has never run live.

## What you get

1. **Per-track upload** (`auto_track_upload=1`): ~3 s after a track ends,
   the mod sends that track through the game's own `UpsertUserAll` request
   (profile, ratings and the rest are built by the game as usual - only the
   playlog list is reduced to the new track).
2. **F9** (`f9_track_upload=1`): same upload, on demand, for the last track
   of the current credit. Usable in the first credit.
3. **No double upload**: when the game runs its normal credit-end save, the
   tracks already accepted by the server are left out of that request and
   put back right after the body is built.

## Config (`mods\modLoaderConfig.ini`, section `[score_upload]`)

| Key | Default | Meaning |
|---|---|---|
| `enabled` | 1 | `0` = fully passive (no hooks fire actions) |
| `auto_track_upload` | 1 | upload every track automatically |
| `f9_track_upload` | 0 | F9 uploads the last track on demand |
| `request_dump` | 0 | write each `UpsertUserAll` body to `mods\score_upload_request_dump_NNN.json` (contains `userId` and `segaIdAuthKey` - debugging only) |

All keys are read at load, so the loader writes every one of them into the
ini with its default. `trigger_uploads` (legacy experiment) is no longer read.

Logs go to `mods\mod_loader.log`, lines prefixed `[score_upload]`:

```
track upload (auto after track): sending the last of N live track(s) ...
track upload: dispatched, awaiting answer
track upload: server accepted (poll=1 ...)
credit-end save: left out N track(s) already uploaded (N -> 0 in this request)
credit-end save: snapshot list restored
```

## How it works

The game keeps two user-data blocks inside `projView::UserClientCtrl` (UC):
a **live** one, to which every finished track is appended immediately, and a
**snapshot** one that is rebuilt from the live one only at credit end and
is what `UpsertUserAll` serializes. That is why calling the upload early
only ever re-sent stale data.

The mod does at track end what the game does at credit end, into a private
buffer:

1. `convert(live, tmp)` - the game's own function that builds an upload
   user-data from the live one.
2. `tmp`'s playlog list is trimmed to its **last node** (the real record of
   the track just played - no field is reconstructed by hand).
3. The game's own step runner dispatches the request, then the mod polls the
   game's own response check every frame until the server answers (the game
   only polls requests it started itself; without this the save gate
   `[save+0x10]` stays at `0x97` and blocks every later save, including the
   game's own).
4. List links are restored and `tmp` is destroyed with the game's own
   destructor, so every allocation is freed by the allocator that made it.

At credit end the game's save runs normally. On entry to the submitter the
accepted tracks are unlinked from the snapshot list; at `submitter+0x5F`
(body built, not yet sent) they are relinked.

### Nothing is hardcoded

Every address and offset is read out of the running build's code at load
(`ResolveLayout` in `src/main.cpp`). They really do differ between builds:

| | 2.50 | 2.47 |
|---|---|---|
| save-client global | `0x01CB554C` | `0x01C74D44` |
| UC -> snapshot userData | `+0x838` | `+0x728` |
| UC -> live userData | `+0x26F0` | `+0x24A8` |
| userData -> playlog list | `+0x4F4` | `+0x434` |

Anchors, in order: the `UpsertUserAll` step runner (the one same-shaped
runner that writes state `0x96`) -> the wrapper that loads the save global
-> the `UserClientCtrl` handler calling that wrapper (gives the two argument
offsets) -> the request builder's read of the list offset -> the snapshot
builder (gives the live offset, the converter and the destructor). Each step
must match exactly once or the feature stays off and the log says which
step failed. `UserClientCtrl` itself is found through RTTI
(`resolve_class_vtable`) and self-verified. The upload submitter is located
by `src/upload_signature.h` (unique on 2.47 and 2.50).

### Safety

- Everything that calls into the game runs inside SEH guards; the list
  pointers are restored in a `__finally`.
- Never timer-driven: the auto trigger fires only when the live list grows
  (a track just ended), waits 3 s, and waits further while any save is in
  flight (ours or the game's). Actions run on the game thread (result-screen
  per-frame slots), never on the render thread.
- No server answer within 20 s -> the save gate is released so the game's
  own credit-end save can never be blocked.
- Crashes are logged by the loader, not by this mod.

## Known limits

- **Private servers only so far.** The request is exactly what the game
  itself would send, but a real server may treat a mid-credit save
  differently. Do not point this at an account you care about.
- Tracks are uploaded one per request; if the server is unreachable a track
  is not retried automatically - it is simply sent by the game's credit-end
  save (it was never marked accepted, so it is not stripped).
- Dedup relies on the snapshot list being an in-order copy of the live list.
  If a credit ever shows a duplicated or missing score, look for the
  `left out N track(s)` line and compare N with the number of uploads.
- **Privacy:** with `request_dump=1`, `mods\score_upload_request_dump_NNN.json`
  is written for every `UpsertUserAll` and contains the full request,
  including `userId` and `segaIdAuthKey`. Do not share these files. The log
  never contains them.
- Server-side, scores uploaded during earlier tests (before the dedup
  change) may still be duplicated and have to be deleted by hand.

## Build

```
cmake -B build -G "Visual Studio 17 2022" -A Win32
cmake --build build --config Release
```

Copy `build/Release/score_upload.dll` into the game's `mods\` folder.
