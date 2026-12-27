// Settings, read once at load from the [quick_retry] section of
// mods\modLoaderConfig.ini. The loader creates the section with these
// defaults on first run, so the player gets a documented file for free.

#pragma once

struct ModAPI;

namespace qr {

// Where the retry is actually executed from.
enum class ExecSite : int {
    Auto = 0,      // prefer a game-thread hook, fall back to the frame callback
    Frame = 1,     // always from on_frame - render thread, riskier
    GameThread = 2 // only from a game-thread hook, never fall back
};

struct Config {
    bool enabled;         // master switch; 0 = the mod observes and does nothing
    bool explore;         // instrumentation run: extra hooks, 3 strategies on 3 keys

    int key[3];           // VK codes (F5/F6/F7)
    int key_strategy[3];  // which strategy each key runs in explore mode
    int strategy;         // strategy bound to key[0] when explore = 0

    int cooldown_ms;      // ignore a new request within this delay
    int death_key;        // quick death key outside explore mode (F4)
    int reselect_key;     // back-to-song-select key outside explore mode (F6)
    int reselect_play_state;  // Play state the after-music transition is redirected to (1)
    int reselect_method;      // 1 = PlayMusic teardown state (default), 0 = Play term slot (crashes next load)
    int reselect_music_state; // PlayMusic state that tears the track down (19)
    int death_method;     // 0 = PlayMusic teardown state (default), 1 = Play term slot (leaves the track alive: crash)
    int death_music_state;  // PlayMusic state that tears the track down (19)
    int card_action;      // what the card does: 0 = quick retry, 1 = quick death, 2 = song select
    unsigned select_mask; // card + exactly these slider cells held -> back to song select
    unsigned death_mask;  // card + exactly these slider cells held -> quick death
    int slider_threshold; // pressure from which a cell counts as held
    bool slider_diag;     // log the held cells, to map them on a cabinet
    bool fast_retry;      // take the game's own restart path (PlayMusic state 6)
    int fast_retry_state; // state requested after state 0 during a retry (6 on 2.45+)
    int target_play_state;  // projGame::Play state to re-enter (11 = PlayMusic)
    int target_music_state; // projGame::PlayMusic state to re-enter (0 = first)
    int state_offset;     // earth::StateMachine<T> state id, documented at this + 0x10
    int init_slot;        // vtable slot of the initFunc dispatcher
    int term_slot;        // vtable slot of its 5-byte neighbour (probable terminate)
    int tick_slot;        // vtable slot that runs every frame on the game thread

    ExecSite exec_site;
    int fallback_frames;  // Auto: frames to wait for a game thread before falling back

    // The real gameplay guard: projGame::Play sits in target_play_state for the
    // whole track, and we track it ourselves from the init-slot hook.
    bool require_play_state;

    // PlayMusic state in which a retry is allowed (15 = playing), -1 = any.
    int retry_music_state;

    // A retry asked for during the fail sequence waits for the animation to end.
    bool defer_during_fail;
    int fail_first_state;    // first PlayMusic state of the end sequence (16)
    int fail_release_state;  // state reached once the animation has played (19)

    // Screen::InGame is a weaker guard and on CHUNITHM Mate on_screen_entered
    // never fires at all, so this is off unless a build is known to support it.
    bool require_ingame;

    // Where the card comes from: 0 = auto (the reader through the game when
    // the loader's recipes allow it, else the segatools key), 1 = segatools
    // key only, 2 = reader only. Never both at once: with keyboard emulation
    // a held Enter would be seen twice.
    int card_source;

    // Card trigger through the key. -1 = find it in segatools.ini the way
    // segatools does, 0 = none, >0 = force this virtual-key code.
    int card_key;

    // Card trigger through the reader.
    int scan_music_state;  // PlayMusic state during which the reader is armed (15 = playing)
    int reader_retry_ms;   // minimum delay between two start_scan calls
    int removal_ms;        // an empty read this long means the card was lifted
    int confirm_grace_ms;  // keep polling confirm() this long after a read ends
    int scan_mode;          // beginScan mode: 1 = login's (1,1,1), 0 = other, 2 = alternate
    bool clean_slate_stop;  // stop_scan before the first read of a song (off: diverges from login)
    int reader_logic;       // 0 = poll every frame, 1 = login-faithful (flag gate)
    int mimic_rearm_ms;     // login mode: restart a read after this long without a card
    int mimic_flag_offset;  // -1 = read from login's code by the SDK, else force this offset

    // Ignore every key while another window has the focus.
    bool require_focus;

    // Observation-only hooks on amdaemon::ctrl::AimeCtrl (see aime_probe.h).
    bool aime_probe;
};

void load_config(const ModAPI* api);
const Config& config();

// Used when on_screen_entered is unavailable: without screen tracking the
// InGame guard would reject every request.
void disable_ingame_guard();

// card_source 0 (auto) resolved to the segatools key.
void use_card_key();

} // namespace qr
