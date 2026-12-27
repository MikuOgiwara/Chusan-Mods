# headphone_audio

Clean sound on headphones and PC speakers.

The game mixes its sound for the cabinet speakers: strong EQs on the bass and
two extra outputs for the cabinet woofers. On headphones or PC speakers this
comes out with far too much bass and saturates. The mod turns that cabinet
voicing off.

## How to use it

Nothing to do: it works as soon as the DLL is in `bin\mods`.

Playing on a real cabinet with its own speakers? Leave this mod out (delete
`headphone_audio.dll`) or set `enabled=0`: the cabinet needs its voicing.

## Settings (optional)

Close the game, open `bin\mods\modLoaderConfig.ini` with Notepad, find
`[headphone_audio]`, change a number, save, start the game.

| key | default | what it does |
|---|---|---|
| `enabled` | 1 | `0` = the mod does nothing |
| `bypass_speaker_eq` | 1 | `0` = keep the cabinet EQs, only change the volumes below |
| `woofer_percent` | 0 | volume of the woofer outputs, in % of the game's volume. Raise it if you miss some bass |
| `music_percent` | 100 | music volume, in % of the game's volume |
| `se_percent` | 100 | sound effects volume, in % of the game's volume |
