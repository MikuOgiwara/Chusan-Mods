# fastboot_mod

The game starts faster: the attract screen comes after about 28 seconds
instead of about 76. (on my machine)
This mods have not be tested on a cabinet.

## How to use it

Nothing to do: it works as soon as the DLL is in `bin\mods`.

## Settings (optional)

Close the game, open `bin\mods\modLoaderConfig.ini` with Notepad, find
`[fastboot_mod]`, change a number, save, start the game.

| key | default | what it skips |
|---|---|---|
| `skip_start_delay` | 1 | the delay before the network test of the power-on screen (2 to 35 seconds in the game) |
| `skip_test_waits` | 1 | the pause on the power-on test screen (4 seconds) |
| `skip_mecha_waits` | 1 | the pause during the hardware initialisation (8 seconds) |
| `skip_delivery_check` | 1 | the 10 seconds wait for the delivery server |
| `trace_boot` | 0 | leave at 0 (writes how long each step takes, for bug reports only) |

## If something looks wrong

| what happens | what to do |
|---|---|
| on a **real cabinet**, the slider or the LEDs behave strangely after the start | set `skip_mecha_waits=0` and report it |
| your setup really uses a delivery server | set `skip_delivery_check=0` |

This mod has only been run with emulated hardware. On a real cabinet, watch
the slider and the LEDs after the start.
