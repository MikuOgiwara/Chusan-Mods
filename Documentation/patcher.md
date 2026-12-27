# patcher

A set of small game tweaks. **All of them are off by default**: you choose
which ones to turn on.

## How to turn a tweak on

1. Close the game.
2. Open `bin\mods\modLoaderConfig.ini` with Notepad and find `[patcher]`.
3. Change `0` to `1` on the line of the tweak you want.
4. Save the file and start the game.

## The tweaks

| I want... | line to set to `1` |
|---|---|
| shared audio instead of exclusive audio | `force_shared_audio_mode` |
| stereo audio output | `force_2ch_audio` |
| no countdown at song select | `disable_song_select_timer` |
| every countdown fixed at 999 | `all_timers_999` |
| to play on a server without encryption | `no_encryption_1` **and** `no_encryption_2` |
| head-to-head (2 cabinets) | `head_to_head_patch` |
| to start on a screen that is not 1080p | `bypass_1080p_check` |
| to start on a screen that is not 120 Hz | `bypass_120hz_check` |
| to skip the AppUser check (2.47, 2.50, 2.55). **Needed on 2.55**: without it the game closes when a play starts | `bypass_appuser_check` |
| FREE PLAY always shown | `force_free_play_text` |
| to skip the map select intro | `skip_map_animation` |

Some servers need both `no_encryption_1` and `no_encryption_2`; with only one
of them the game can hang at the start.

## Tweaks with a number or a text

These need two lines: the tweak itself set to `1`, **and** its `_value` line
with your number. The `_value` lines appear in the file after the first
launch of the game with the mod.

| I want... | lines |
|---|---|
| a different map select countdown (the game uses 60 seconds) | `map_selection_timer=1` and `map_selection_timer_value=30` |
| a different ticket select countdown (the game uses 30) | `ticket_selection_timer=1` and `ticket_selection_timer_value=15` |
| a different course select countdown (the game uses 60) | `course_selection_timer=1` and `course_selection_timer_value=30` |
| another text instead of FREE PLAY (127 characters at most, needs `force_free_play_text=1`) | `custom_free_play_text=1` and `custom_free_play_text_value=` your text |

## Not with freedom_mod

`maximum_tracks_numeric` (with its `_value`) and `unlimited_max_tracks` change
the number of tracks per credit. **Leave them off when freedom_mod is
installed**: it already sets it.

## Good to know

- An old `bin\mods\patches.ini` is only used the first time, to fill in these
  lines.