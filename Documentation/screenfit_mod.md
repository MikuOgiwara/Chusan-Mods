# screenfit_mod

Fixes the lanes when your screen is smaller than 32".

On a small screen the lanes look thinner than the keys of the touch slider, so
what you see does not line up with what you touch. This mod makes the lanes
wide again. Only the lanes change: score, gauge and menus stay as they are.

Works on 2.55, 2.50 and 2.47.

## Install

1. Close the game.
2. Copy `screenfit_mod.dll` into the `bin\mods` folder of the game (where the
   other mods are).
3. Start the game once, then close it.
4. Open `bin\mods\modLoaderConfig.ini` with Notepad and look for
   `[screenfit_mod]`.
5. Replace the number after `screen_inches=` with the size of your screen in
   inches (it is written on the screen's box or label). Examples:

   ```
   screen_inches=24
   screen_inches=27
   screen_inches=21.5
   ```

6. Save the file and start the game. That is all.

Leave `screen_inches=32` and nothing changes.

To remove the mod, delete `screenfit_mod.dll`.

## If something looks wrong

Close the game, change the number, save, start the game again.

| what you see | what to change in `[screenfit_mod]` |
|---|---|
| the outer lanes are cut off on the sides of the screen | `width_percent=120` (try 110 if still cut) |
| the lanes are too high or too low on the screen | `shift_percent=5` moves them up, `shift_percent=-5` moves them down |
| you want the notes to arrive later and look like the cabinet | `height_percent=0` |

To go back to normal, put `width_percent=0`, `shift_percent=0` and
`height_percent=100`.

## Nothing changes?

Check that the line `screen_inches=` is not `32`, and that you saved the file
with the game closed. If it still does not work, send `bin\mods\latest.log`
and `bin\mods\modLoaderConfig.ini` in an issue on this page.
