# fastboot-mod

Makes the game reach the attract screen faster after launch, by cutting the
fixed waits of the boot sequence. The checks themselves still run; only the
time spent waiting on a timer is removed.

Built with the SDK only (`sdk/include/chusan/modapi.h`): `scan_pattern`,
`read_memory`, `apply_patch`, `install_mid_hook`, `resolve_class_vtable`,
`get_config_int`, `log`. Nothing is hardcoded: each wait is found by a
signature that is unique in the game's code, its bytes are checked, and the
change is written by the loader's verified `apply_patch`. A wait that is not
found, or does not hold the game's own bytes, is left as is with a log line.

## Install

Copy `fastboot_mod.dll` into the game's `bin\mods\` folder. On the first
launch the loader writes this section into `bin\mods\modLoaderConfig.ini`.
Settings are read when the game starts: restart after a change.

```ini
[fastboot_mod]
trace_boot=0
skip_start_delay=1
skip_test_waits=1
skip_mecha_waits=1
skip_delivery_check=1
```

## Settings

| key | default | what it cuts | measured on 2.50 |
|---|---|---|---|
| `skip_start_delay` | `1` | the delay before the network test of the power-on screen: `(setting % 30 + 2 + ip % 5)` seconds, 2 to 35 s, a plain timer | 19.0 s |
| `skip_test_waits` | `1` | the three pauses of the power-on test screen (1 s, 2 s, 1 s) | 4.0 s |
| `skip_mecha_waits` | `1` | hardware initialisation: the 5 s countdown, the 1 s before the board check, the 2 s on its result. The board check itself and its 10 s timeout are kept | 8.0 s |
| `skip_delivery_check` | `1` | the 10 s timeout of the delivery server check. With `1` the check gets no time to answer: set `0` on a setup that really uses a delivery server | 10.0 s |
| `trace_boot` | `0` | nothing; diagnostic: logs every state change of the boot sequence with the time spent in each state and since the process started | |

`0` = left as in the game, `1` = cut.

## What the boot does (traced live, 2.50, 2026-10-01)

76 s from launch to the attract screen:

| time | step | cut |
|---|---|---|
| 8.6 s | process start, before `projGame::PowerOn` | no |
| 23.7 s | `PowerOnLoad`: data loading (17.1 s), graphic data (5.5 s), 1 s | no (real work) |
| 1.0 s | `PowerOnTest` state 1 | `skip_test_waits` |
| 19.0 s | `PowerOnTest` state 2, start delay | `skip_start_delay` |
| 0.4 s | `PowerOnTest` state 3, `projView::NetworkTest` (IP ADDRESS ... MATCHING SERVER) | no |
| 3.0 s | `PowerOnTest` states 4 and 6 | `skip_test_waits` |
| 5.0 s | `InitializeMecha` state 0, countdown | `skip_mecha_waits` |
| 2.4 s | `InitializeMecha` state 6, board check after 1 s | `skip_mecha_waits` (the 1 s) |
| 2.0 s | `InitializeMecha` state 7 | `skip_mecha_waits` |
| 10.0 s | `InitializeCollab` state 0, delivery server check timing out | `skip_delivery_check` |

About 41 s of the 76 s are timers.

## How

Timed states compare the elapsed milliseconds to a constant
(`cmp eax, imm32` then `jb` / `jbe` = keep waiting); the constant becomes 0.
The start delay is computed, so the `mov esi, eax` that keeps it becomes
`xor esi, esi` in that state only (the function that computes it has another
caller). The table of cuts is `kCuts` in `src/sites.h`.

`scan_pattern` gives an RVA and `apply_patch` takes a file offset: the mod
converts with the section table read from the module's PE headers.

2.47: the signatures are unique there too. In the 2.47 executable used for
the tests the last test screen wait is already patched on disk, so that one
is reported "not found" and skipped.

## Build and test

```
cmake -B build -G "Visual Studio 17 2022" -A Win32
cmake --build build --config Release
build\Release\fastboot_sites_test.exe     # checks on real 2.47 / 2.50 bytes
```

`tests/real_bytes.h` is generated from the two executables.

## Live results

2.50, 2026-10-01, all four cuts on: the 8 patches applied, attract screen
reached **28 s** after launch instead of 76 s. Everything after the loading
(power-on test, hardware initialisation, delivery check) now takes 1.6 s
instead of 43.8 s; the game reached the attract screen normally.

What is left: 8.9 s before `projGame::PowerOn` starts, then `PowerOnLoad`
(11.0 s data, 5.3 s graphic data, 1.0 s timer). Not looked at yet.

2.47, 2026-10-02: works (tested by the user).

Not tested: a real cabinet (slider / LED boards with `skip_mecha_waits`).
