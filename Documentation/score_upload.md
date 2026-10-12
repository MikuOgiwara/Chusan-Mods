# score_upload

Sends each track to the server right after it ends, instead of at the end of
the credit.

## How to use it

Nothing to do: about 3 seconds after each track, its score is sent.

If you want to send the last track yourself, turn on `f9_track_upload` (see
below) and press **F9**.

Only used against private servers so far.

## Settings (optional)

Close the game, open `bin\mods\modLoaderConfig.ini` with Notepad, find
`[score_upload]`, change a number, save, start the game.

| key | default | what it does |
|---|---|---|
| `enabled` | 1 | `0` = the mod does nothing |
| `auto_track_upload` | 1 | `1` = each track is sent about 3 seconds after it ends |
| `f9_track_upload` | 0 | `1` = F9 sends the last track when you press it |
| `request_dump` | 0 | **leave at 0** (see below) |

## Important

`request_dump=1` saves the full request sent to the server in files named
`score_upload_request_dump_*.json`. Those files contain your **account key**.
Never send them to anyone, and leave `request_dump` at 0 unless you were
asked to turn it on.
