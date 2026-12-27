# screenfit-mod

The game's picture is made for a 32" screen: on the cabinet, the lanes arrive
at the judgement line exactly as wide as the touch slider below. With a
slider of that size and a **smaller screen**, the whole picture shrinks and
the lanes no longer line up with the keys.

This mod redraws the play field so that it does: the lanes are widened by
`32 / screen size`, the rest of the picture (score, gauge, jacket, menus) is
left as it is. The height of the field, where it sits and how much of its
length stays visible are settings.

Built with the SDK only (`resolve_class_vtable`, `read_memory`,
`install_mid_hook`, `on_frame`, `get_config_int`, `get_config_string`, `log`,
header `chusan/code.h`). Nothing is hardcoded.

## Settings

`mods\modLoaderConfig.ini`, section `[screenfit_mod]` (written on first
launch, read when the game starts):

| key | default | effect |
|---|---|---|
| `enabled` | `1` | `0` = the mod does nothing |
| `screen_inches` | `32` | diagonal of your screen (16:9), decimals allowed (`23.8`). `32` = nothing changes |
| `width_percent` | `0` | width of the field in percent; `0` = computed from `screen_inches` (24" gives 133) |
| `height_percent` | `100` | height of the field in percent; `0` = same as the width (plain zoom) |
| `anchor_percent` | `0` | the height on the screen that stays in place when the height changes: `0` = bottom edge, `100` = top edge |
| `shift_percent` | `0` | moves the field up (negative = down), in percent of the screen height |
| `everywhere` | `0` | `1` = also changes the 3D scenes outside a track |

### Which values

- **Only `screen_inches`** (default): the lanes get their real width, the
  field keeps its height. Notes are as wide as the keys; they look a bit
  flatter than on a cabinet, and the lanes open a little more.
- **`height_percent=0`**: plain zoom from the bottom edge - the exact
  picture of the cabinet, of which the screen shows the bottom middle part.
  The far end of the field leaves the top of the screen: notes appear later.
- Anything in between, with `height_percent` and `shift_percent`, to line
  the lanes up with the keys for where the screen stands above the slider.

A field wider than the screen is cut on the sides: below about 22", the
outer lanes at the judgement line are partly off screen with the automatic
width - set `width_percent` by hand.

## How it works

The game draws the 3D field with vertex shaders and hands them its camera as
4x4 matrices (`IDirect3DDevice9::SetVertexShaderConstantF`). The mod changes
those matrices on their way to the GPU: in a camera matrix, the screen
position of a point is `x/w`, `y/w`, so replacing the x and y parts by
`sx * x + ox * w` and `sy * y + oy * w` scales and moves the drawn picture
without touching the depth. Everything the camera shows follows - lanes,
notes, air notes, the stage behind.

The 2D interface is not concerned: its matrices are flat (their `w` part is
`0, 0, 0, 1`), which is how the mod tells them apart, and the game places
those elements itself.

The change is only applied during a track. `projGame::PlayMusic` has one
function the game calls every frame while a track is on screen (found by its
shape among the first slots of the class's table); the mod hooks its entry
and notes the frame. Camera matrices of a frame where that function did not
run are left alone, so the 3D scenes of the menus are not stretched.

The device is reached through `on_frame`; slot 94 of the device's table is
the documented D3D9 order, not a game offset.

## Known limits / to check live

- Run in game 2026-10-03 on 2.50 with `screen_inches=24`: the field is
  widened during a track. Not run on 2.47 (the code shape is checked by the
  tests on its bytes).
- Elements of the interface that the game places by itself on top of the
  field (2D effects tied to a lane, if any) do not follow the field.
- With a height under 100 % or a field moved down, the picture shows what is
  beyond the game's own view: objects the game stops drawing at the edge of
  its view may appear or vanish there.
- The screen is assumed to be 16:9.
- A mod that also hooks the entry of PlayMusic's per-frame function would
  hide it from this one (none does today).

## Build and test

```
cmake -B build -G "Visual Studio 17 2022" -A Win32
cmake --build build --config Release
build\Release\screenfit_fit_test.exe     # checks on real 2.47 / 2.50 bytes
```

`tests/real_bytes.h` is generated from the two executables.
