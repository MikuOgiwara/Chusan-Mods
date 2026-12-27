# Headphone Audio

The game mixes its sound for the cabinet: SEGA's EQs make up for the small
cabinet speakers (about +15 dB between 40 and 60 Hz on the music) and two
buses feed the cabinet woofers. On headphones or PC speakers in stereo this
comes out heavily bass boosted and saturates. The mod turns that voicing off:

- bypasses the speaker EQs (`Phone_2pass` 32-band EQ, `BGM_Main` and
  `SE_Main` 3-band EQs);
- sets the woofer buses (`BGM_Sub`, `SE_Sub`) to `woofer_percent` of their
  volume (0 by default).

## How it works

The mod calls CRI's own ASR rack functions (bus volume, effect bypass) on the
default rack the game attaches `DspBusSetting_0` to, found by signature
(unique on 2.47 and 2.50). The game's bus volumes are read before the first
change; the state is set again about once a second, in case the game attaches
its DSP setting again. If a function is not found the mod logs it and stays off.

## Config (`mods\modLoaderConfig.ini`, section `headphone_audio`)

| key | default | |
|---|---|---|
| `enabled` | 1 | 0 turns the mod off |
| `bypass_speaker_eq` | 1 | 0 keeps the cabinet EQs |
| `woofer_percent` | 0 | woofer buses, % of the game's volume |
| `music_percent` | 100 | `BGM_Main`, % of the game's volume |
| `se_percent` | 100 | `SE_Main`, % of the game's volume |

## Building

See the header of `CMakeLists.txt`.
