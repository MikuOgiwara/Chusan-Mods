# timesave-mod

Skips screens and waits that only cost time: the attention screen after the
card, the ticket select screen, the map progress screen after the result.
Works on 2.47 and 2.50 (nothing is hardcoded: every address and offset is
read from the game's code at load; a screen whose code is not recognised is
left as is, with the reason in the log).

## Install

Copy `timesave_mod.dll` into the game's `bin\mods\` folder. On the first
launch the loader writes the section below, with the defaults, into
`bin\mods\modLoaderConfig.ini`. Settings are read once, when the game starts:
**restart the game after a change**.

```ini
[timesave_mod]
skip_attract_intro=1
skip_attention=1
attention_ms=0
ticket=-1
skip_map_result=0
trace_result=0
```

## Settings

| key | default | values |
|---|---|---|
| `skip_attract_intro` | `1` | `0` / `1` |
| `skip_attention` | `1` | `0` / `1` |
| `attention_ms` | `0` | `0` to `4000` (ms) |
| `ticket` | `-1` | `-1`, `0`, or a ticket id |
| `skip_map_result` | `0` | `0` / `1` / `2` |
| `trace_result` | `0` | `0` / `1` |

### `skip_attract_intro` - warning and logo pages of the attract screen

The pages shown at the start of the attract screen (the "THIS GAME IS TO BE
USED ONLY IN JAPAN" warning, the logos). The game refuses the card until
they are over.

- `1` (default): no wait on each page (game: 10 s, 2 s, 2 s, 2 s depending on
  the page); they only play their in / out animations.
- `0`: left as in the game.

Written with the loader's verified patch: unlike the other settings it is
not undone if the mod is unloaded while the game runs.

### `skip_attention` - attention screen after the card

The "do not hit the pad / keep your head away" screen shown after card-in.

- `1` (default): its waits are shortened to `attention_ms`.
- `0`: the screen is left as in the game.

### `attention_ms` - time left on that screen

Only used when `skip_attention=1`. How long each page stays, in milliseconds.
The game waits 4000 ms on the first page and 3000 ms on the second one (shown
only in some cases).

- `0` (default): the page only plays its in / out animations.
- e.g. `1000`: each page stays one second.
- Never longer than the game's own wait; a negative value counts as `0`.

### `ticket` - ticket select screen

Picks the ticket automatically and passes the screen.

- `-1` (default): the screen is left as in the game, the player chooses.
- `0`: always "no ticket".
- any other number: the **id of the ticket** to pick, e.g. `ticket=2070`.

If that ticket is not offered on a play, the mod picks "no ticket". A paid
ticket is bought exactly as if the player had pressed the decide button, the
confirm dialog is skipped: **meant for free play cabinets**. The purchase
itself still takes about 2.5 s (the game waits for its confirmation).

Ticket ids on MATE 2.50 (`data\A000\ticket\ticket*\Ticket.xml`, `<name><id>`):

| id | ticket |
|---|---|
| `110` | standard |
| `302` / `312` / `313` / `314` | character EXP x3 / x6 / x9 / x12 |
| `320` / `321` | EXP stock |
| `801` | all difficulties |
| `2020` / `2040` / `2060` / `2070` | map x2 / x3 / x4 / x5 (premium) |
| `3060` / `3090` / `3120` | character EXP x6 / x9 / x12 (premium) |
| `5020` / `5040` / `5060` / `5070` | map x2 / x3 / x4 / x5 (present) |
| `5510` | daily SPECIAL |

Ids can differ on another version or option pack. The log lists the ids
offered on each play: `ticket: offered on this play: ...`.

### `skip_map_result` - map progress screen after the result

The slow screen after the score, where the character walks on the map and
rewards are shown.

- `0` (default): the screen is left as in the game.
- `1`: the screen is never shown. Map progress and unlocks **are still
  saved** (visible on the next map select); only the animations are not
  played, so the player does not see "character unlocked" and the like.
  Fastest. Tested live on 2.50.
- `2`: the screen is shown and the mod presses the game's own SKIP button as
  soon as it appears. Keeps the reward animations, saves less time.
  **Not tested live yet.**

### `trace_result` - diagnostic

- `0` (default): off.
- `1`: logs every state change of the result screen and every step of the
  map progress screen, with the time spent in each. Only useful to find
  which step is slow; leave it off otherwise.

## Log

The mod writes to the loader's log (`bin\mods\mod_loader.log`, or
`bin\mods\latest.log` when the loader's `latest_log` flag is on), lines
tagged `timesave_mod`. At load, one line per feature says what was applied
or why it was left as is.

## How it works

### Entry attention screen

`projGame::Entry` state `State_Attention` (index 11 of 112 on 2.50) creates an
`EntryAttention` object driven by a `projSys::Mode<EntryAttention,5>`:

| step | what |
|---|---|
| 0 | show the page (voice `0x99`), wait **4000 ms** |
| 1 | depending on two flags given at creation: step 2 or straight to 3 |
| 2 | second page (voice `0x110`), wait **3000 ms** |
| 3 | out animation, wait until it is done |
| 4 | done: Entry moves on |

The mod patches the imm32 of the two `push <ms>` that start those waits,
found by signature (`src/sites.h`), unique on 2.47 and 2.50. Before writing it
checks: the code shape, the original value (4000 / 3000), and that both sites
start the same timer function. Both or none; restored on unload. The game
still runs its own steps (page shown, out animation, cleanup), only the idle
waits are shorter.

### Attract intro pages

`projView::AdvertiseLogoObject::Impl` state 1 walks 6 pages; a table gives
each page its in / out animations and a duration (10000, 2000, 2000, 0, 2000,
0 ms on 2.47 and 2.50). Pages 0 to 4 disable the card entry, page 5 (the
title loop) enables it. The wait of a page starts with
`push dword [edi*4 + durations]; lea ecx,[esi+timer]; call timerStart`: the
mod replaces that push with `push 0`, found by signature, written with the
SDK's `apply_patch` (file offset computed from the module's PE headers).

### Ticket select screen

`projView::PlayTicketSelectObject::Impl` shows the list (a vector of 0x14-byte
items, the ticket id at +0x10 of each). Its decide button handler reads the
cursor entry, takes the list item at that index, asks the item's kind and
either decides at once (kind 0, "decided" state) or asks for a confirm dialog
(buy: kind 1; use an owned ticket: kind 2/3/4). `projGame::PlayTicketSelect`
then does the purchase / use and stores the ticket in the credit data.

The mod, on the first frame the list is browsable (mid-hook on the browse
update, `esi` = Impl): finds the wanted ticket id in the list, points
the game's own cursor entry (from its cursor function) at that index, calls
the game's decide handler, puts the cursor back, and turns a requested
confirm dialog into "decided". "No ticket" replays the game's own button (its item,
kind 0, decided). Every function, offset and state comes from the decide and
no-ticket handlers, the list walk and the ticket-id read (`src/sites.h`),
unique and identical on 2.47 and 2.50; the browse-update signature is built
from those offsets and checked to call the same functions.

### Map progress screen (after the result)

Traced live (2.50): after the score screen, `PlayMusicResultAllObject::Impl`
enters state 32, starts `PlayMusicResultMapObject` (the map progress
animation, its state 1) and waits for it (then 33).

Mode 1: at the entry of state 32 the game already has a branch that skips
all that and goes straight to 34 (when two flags or two credit conditions say
there is no map screen). The mod turns that first `je` into `jmp` (restored
on unload); the branch target is checked to be the "next state = ..." block
of the same state machine (next-state field read from the object's tick,
found by RTTI). Tested live on 2.50 (2026-10-01): map progress and unlocks
are kept (seen on the next map select), only the animations are not shown.

Mode 2: `PlayMusicResultMapObject::Impl` runs two sequencers: the whole screen
(1 running, 3 done) and the animation steps (0x2B steps, each waiting on
timers / animations). Its per-frame update handles three buttons; the first
is SKIP: a "usable" flag, a delay timer (500 ms after it appears) and a
"pressed" flag the steps consume to cut their counting animations.

The mod hooks that update (`esi` = Impl) and, whenever SKIP is usable and not
yet pressed, clears the button's delay with the game's own timer reset and
calls the game's own press handler - a player hitting SKIP at once, every
time. The two other buttons (a choice with its own timeout) are left alone.
Sequencer offsets, flags, timers and both functions are read from the update,
its step getter and the handler (`src/sites.h`); they differ between 2.47 and
2.50 (flags at +0x474 / +0x478).

## Build and test

```
cmake -B build -G "Visual Studio 17 2022" -A Win32
cmake --build build --config Release
build\Release\timesave_sites_test.exe     # checks on real 2.47 / 2.50 bytes
```

Copy `build/Release/timesave_mod.dll` into the game's `mods\` folder.
`tests/real_bytes.h` is generated from the two executables.

## Live results

- Ticket select: works on 2.50 (2026-09-30), `ticket=2070` (premium map x5,
  bought): ids in the log match Ticket.xml, decided 0.3 s after the screen
  opens; the ~2.6 s left are the game's purchase: `PlayTicketSelect` starts
  it and waits for its confirmation (its only timer, 3 s, just shows a
  "please wait" message when the purchase is slow). No fixed wait to cut;
  not waiting for the confirmation would leave a ticket active without a
  recorded purchase, so it is left as is.
- Attention screen: works on 2.50 (2026-09-30), `attention_ms=0`, screen
  cleaned up normally before the next login step.
- 2.47 (2026-10-02): works, tested by the user.
