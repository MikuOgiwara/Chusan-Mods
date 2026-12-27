#include "retry.h"

#include <chusan/glue.h>
#include <chusan/modapi.h>

#include <windows.h>

#include <cstdio>
#include <cstring>

#include "config.h"
#include "log.h"
#include "sm.h"

namespace qr::retry {

namespace {

volatile long g_pending = 0;        // strategy 1..3, 0 = nothing requested
volatile long g_pending_frames = 0; // frames elapsed since the request
volatile long g_executing = 0;      // reentrancy guard: the retry re-enters our own hooks
volatile long g_screen = -1;        // Screen::Unknown

ULONGLONG g_last_exec_ms = 0;

// Retry asked for during the end sequence (skill or track skip animation):
// held until the animation has played out - interrupting it leaves the game
// skipping it on the next fail - then run in place of the teardown state
// (see on_music_init).
volatile long g_deferred = 0;  // strategy, 0 = none

const char* strategy_name(int strategy) {
    switch (strategy) {
        // Confirmed no-op: returns cleanly, nothing moves.
        case 1:  return "S1 play state+init";
        // Confirmed to restart the PlayMusic sub-machine (15 -> 0 -> 1 -> 2),
        // but without tearing the running state down first.
        case 2:  return "S2 playmusic state+init";
        // Confirmed to end the track: Play goes to 12 (PlayMusicResult).
        case 3:  return "S3 play term+state+init";
        // Same as S2 but terminates the running state first, the way the
        // engine itself does before re-entering.
        case 4:  return "S4 playmusic term+state+init";
        // Terminate only: let the engine decide what comes next.
        case 5:  return "S5 playmusic term only";
        case kQuickDeath: return "quick death";
        case kReselect: return "back to song select";
        default: return "unknown";
    }
}

bool can_use(const sm::Machine& m, int slot) {
    return m.vtable != 0 && m.instance != nullptr &&
           m.slot_count > static_cast<unsigned>(slot);
}

// Every call below jumps straight into game code. A fault here would take the
// whole process down - install_inline_hook-style, the loader's guard does not
// cover it - so it runs under its own __try. No non-POD locals: MSVC refuses
// __try in a function that needs object unwinding.
bool invoke_strategy(int strategy) {
    const Config& c = config();
    sm::Machine& play = sm::play();
    sm::Machine& music = sm::music();

    __try {
        switch (strategy) {
            case 1:
                if (!can_use(play, c.init_slot)) return false;
                sm::write_state(play.instance, c.target_play_state);
                chusan::call_virtual<void>(play.vtable, c.init_slot, play.instance);
                return true;

            case 2:
                if (!can_use(music, c.init_slot)) return false;
                sm::write_state(music.instance, c.target_music_state);
                chusan::call_virtual<void>(music.vtable, c.init_slot, music.instance);
                return true;

            case 3:
                if (!can_use(play, c.init_slot) || !can_use(play, c.term_slot)) return false;
                chusan::call_virtual<void>(play.vtable, c.term_slot, play.instance);
                sm::write_state(play.instance, c.target_play_state);
                chusan::call_virtual<void>(play.vtable, c.init_slot, play.instance);
                return true;

            case 4:
                if (!can_use(music, c.init_slot) || !can_use(music, c.term_slot)) return false;
                chusan::call_virtual<void>(music.vtable, c.term_slot, music.instance);
                sm::write_state(music.instance, c.target_music_state);
                chusan::call_virtual<void>(music.vtable, c.init_slot, music.instance);
                return true;

            case 5:
                if (!can_use(music, c.term_slot)) return false;
                chusan::call_virtual<void>(music.vtable, c.term_slot, music.instance);
                return true;

            case kReselect:
                if (c.reselect_method == 1) {
                    // Let PlayMusic run its own teardown (19 -> 20): cutting Play
                    // directly leaves the track's objects alive and the next
                    // song crashes while loading (measured).
                    if (!can_use(music, c.init_slot)) return false;
                    sm::write_state(music.instance, c.reselect_music_state);
                    chusan::call_virtual<void>(music.vtable, c.init_slot, music.instance);
                    return true;
                }
                if (!can_use(play, c.term_slot)) return false;
                chusan::call_virtual<void>(play.vtable, c.term_slot, play.instance);
                return true;

            case kQuickDeath:
                if (c.death_method == 1) {
                    // Terminate projGame::Play's PlayMusic state: straight to the result.
                    if (!can_use(play, c.term_slot)) return false;
                    chusan::call_virtual<void>(play.vtable, c.term_slot, play.instance);
                    return true;
                }
                // PlayMusic's own teardown (19 -> 20), then Play's natural move to
                // the result. Terminating Play directly (method 1) leaves the
                // track alive - music keeps playing, then a crash (measured).
                if (!can_use(music, c.init_slot)) return false;
                sm::write_state(music.instance, c.death_music_state);
                chusan::call_virtual<void>(music.vtable, c.init_slot, music.instance);
                return true;

            default:
                return false;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// ---------------------------------------------------------------- fast retry
//
// PlayMusic's state-0 entry handler ends with `mov dword [ecx+0x14], 1`: after
// the teardown of state 0, go to state 1. States 1 and 2 are the ~1.7 s and
// 2.0 s intro waits. The game also has a restart path, state 6, that skips
// them. Patching that
// immediate to 6 for the duration of our own synchronous init call makes the
// retry take the fast path - state 0 still runs, so audio, counters and the
// chart clock are still reset.
//
// Located by signature (unique on 2.47 and 2.50),
// verified byte by byte before any write, patched and restored within the
// same call on the game thread.

constexpr const char* kStateZeroExitPattern =
    "CC CC CC CC CC CC CC CC CC CC CC CC CC CC CC CC CC CC CC 6A 00 ?? ?? ?? ?? "
    "00 00 00 ?? ?? ?? ?? 00 00 68 ?? ?? ?? ?? E8";
constexpr unsigned kImmOffset = 24;  // the 01 of `C7 41 14 01 00 00 00`

std::uint8_t* g_fast_site = nullptr;
bool g_fast_armed = false;       // patch in place, waiting for PlayMusic to leave state 0
ULONGLONG g_fast_armed_ms = 0;
constexpr ULONGLONG kFastMaxMs = 500;

void init_fast_retry(const ModAPI* api) {
    if (!config().fast_retry) {
        logf("fast retry: disabled by fast_retry=0");
        return;
    }
    const std::uintptr_t rva = api->scan_pattern(kModName, kStateZeroExitPattern, 0);
    if (rva == 0) {
        logf("fast retry: signature not found - retries use the normal path");
        return;
    }
    std::uint8_t* imm = reinterpret_cast<std::uint8_t*>(api->get_module_base() + rva + kImmOffset);

    // Expect exactly `C7 41 14 01 00 00 00`: mov dword [ecx+0x14], 1.
    std::uint8_t bytes[7] = {};
    static const std::uint8_t kExpected[7] = {0xC7, 0x41, 0x14, 0x01, 0x00, 0x00, 0x00};
    if (!api->read_memory(imm - 3, bytes, sizeof(bytes)) ||
        std::memcmp(bytes, kExpected, sizeof(bytes)) != 0) {
        logf("fast retry: signature found but the instruction is not the expected one - "
             "retries use the normal path");
        return;
    }
    g_fast_site = imm;
    logf("fast retry: ready (state-0 exit at 0x%08X, fast state %d)",
         reinterpret_cast<unsigned>(imm - 3), config().fast_retry_state);
}

bool write_code_byte(std::uint8_t* where, std::uint8_t value) {
    DWORD old = 0;
    if (!VirtualProtect(where, 1, PAGE_EXECUTE_READWRITE, &old)) return false;
    *where = value;
    VirtualProtect(where, 1, old, &old);
    FlushInstructionCache(GetCurrentProcess(), where, 1);
    return true;
}

// ---------------------------------------------------------------- reselect
//
// Ending projGame::Play's PlayMusic state goes to 12 (PlayMusicResult) through
// `mov dword [esi+0x14], 12`; the selection flow then picks its next state
// with `lea ecx, [ecx*2+2]`. Patching
// them to 1 and +4 makes the credit go back to song select instead of
// the result screen. Both signatures unique on 2.47 and 2.50; bytes verified
// before any write; restored as soon as the transitions are through.

struct CodeImm {
    const char* name;
    const char* pattern;
    unsigned imm_offset;
    std::uint8_t expected[7];
    std::uint8_t* imm;
    std::uint8_t original;
    bool patched;
};

CodeImm g_after_music = {
    "after-music state",
    "44 24 0C 00 00 00 00 50 C7 44 24 14 03 00 00 00 E8 ?? ?? ?? ?? C7 46 14 0C 00 00 00 "
    "5E 83 C4 08 C3 CC CC CC CC CC CC CC",
    24, {0xC7, 0x46, 0x14, 0x0C, 0x00, 0x00, 0x00}, nullptr, 0, false};

CodeImm g_select_step = {
    "select step",
    "00 00 00 E8 ?? ?? ?? ?? 33 C9 84 C0 5F 0F 94 C1 5E 5B 8D 0C 4D 02 00 00 00 89 4D 14 "
    "5D 59 C3 CC CC CC CC CC CC",
    21, {0x8D, 0x0C, 0x4D, 0x02, 0x00, 0x00, 0x00}, nullptr, 0, false};

ULONGLONG g_reselect_ms = 0;
constexpr int kPlaySelectState = 6;  // projGame::Play state 6, PlaySelect
constexpr ULONGLONG kReselectMaxMs = 5000;

void locate_imm(const ModAPI* api, CodeImm& p) {
    const std::uintptr_t rva = api->scan_pattern(kModName, p.pattern, 0);
    if (!rva) {
        logf("reselect: %s signature not found", p.name);
        return;
    }
    std::uint8_t* imm = reinterpret_cast<std::uint8_t*>(api->get_module_base() + rva + p.imm_offset);
    std::uint8_t bytes[7] = {};
    if (!api->read_memory(imm - 3, bytes, sizeof(bytes)) || std::memcmp(bytes, p.expected, 7) != 0) {
        logf("reselect: %s instruction is not the expected one", p.name);
        return;
    }
    p.imm = imm;
    p.original = p.expected[3];
}

bool patch_imm(CodeImm& p, std::uint8_t value) {
    if (!p.imm || !write_code_byte(p.imm, value)) return false;
    p.patched = true;
    return true;
}

void unpatch_imm(CodeImm& p) {
    if (!p.patched) return;
    p.patched = false;
    if (!write_code_byte(p.imm, p.original)) {
        logf("reselect: could NOT restore the %s byte - disabling reselect", p.name);
        p.imm = nullptr;
    }
}

bool reselect_available() {
    return g_after_music.imm && g_select_step.imm;
}

void restore_reselect_patches() {
    if (!g_after_music.patched && !g_select_step.patched) return;
    const int play = sm::play().last_state;
    const bool timed_out = GetTickCount64() - g_reselect_ms >= kReselectMaxMs;
    if (g_after_music.patched && (play != config().target_play_state || timed_out)) {
        unpatch_imm(g_after_music);
        logf("reselect: after-music patch removed (Play now %d)", play);
    }
    if (g_select_step.patched && ((play >= 4 && play != config().target_play_state) || timed_out)) {
        unpatch_imm(g_select_step);
        logf("reselect: select-step patch removed (Play now %d)", play);
    }
}

void restore_fast_patch() {
    if (!g_fast_armed) return;
    const bool left_zero = sm::music().last_state != 0;
    const bool timed_out = GetTickCount64() - g_fast_armed_ms >= kFastMaxMs;
    if (!left_zero && !timed_out) return;
    g_fast_armed = false;
    if (!write_code_byte(g_fast_site, 0x01)) {
        logf("fast retry: could NOT restore the state-0 exit byte - disabling fast retry");
        g_fast_site = nullptr;
        return;
    }
    logf("fast retry: patch removed (%s, PlayMusic now %d)",
         left_zero ? "left state 0" : "timeout", sm::music().last_state);
}

void execute(int strategy, const char* site) {
    if (InterlockedCompareExchange(&g_executing, 1, 0) != 0) {
        logf("retry ignored: already executing");
        return;
    }

    sm::Machine& play = sm::play();
    sm::Machine& music = sm::music();
    int play_before = -1, music_before = -1;
    sm::read_state(play.instance, &play_before);
    sm::read_state(music.instance, &music_before);

    logf("retry: running %s from %s (thread=%lu, Play state=%d, PlayMusic state=%d)",
         strategy_name(strategy), site, GetCurrentThreadId(), play_before, music_before);

    // Only S2 re-enters PlayMusic state 0 - the only one the patch applies to.
    const bool fast = g_fast_site != nullptr && strategy == 2 &&
                      write_code_byte(g_fast_site, static_cast<std::uint8_t>(config().fast_retry_state));
    if (strategy == kReselect) {
        if (!reselect_available()) {
            logf("reselect: unavailable on this build - ignored");
            InterlockedExchange(&g_executing, 0);
            return;
        }
        patch_imm(g_after_music, static_cast<std::uint8_t>(config().reselect_play_state));
        patch_imm(g_select_step, 4);
        g_reselect_ms = GetTickCount64();
    }
    const bool ok = invoke_strategy(strategy);
    // State 0's exit handler runs on the next update, not inside init: the
    // patch stays until PlayMusic leaves state 0 (see restore_fast_patch).
    if (fast) {
        g_fast_armed = true;
        g_fast_armed_ms = GetTickCount64();
        logf("retry: fast path armed (state 0 -> %d)", config().fast_retry_state);
    }

    int play_after = -1, music_after = -1;
    sm::read_state(play.instance, &play_after);
    sm::read_state(music.instance, &music_after);
    logf("retry: %s, Play %d -> %d, PlayMusic %d -> %d",
         ok ? "returned normally" : "FAULTED (caught)",
         play_before, play_after, music_before, music_after);

    g_last_exec_ms = GetTickCount64();
    InterlockedExchange(&g_executing, 0);
}

// Consumes the parked request, if the site is allowed to run it.
void consume(const char* site, bool is_game_thread) {
    const long strategy = InterlockedExchange(&g_pending, 0);
    if (strategy == 0) return;

    InterlockedExchange(&g_pending_frames, 0);

    char site_buf[128];
    std::snprintf(site_buf, sizeof(site_buf), "%s (%s)", site,
                  is_game_thread ? "game thread" : "render thread");
    execute(static_cast<int>(strategy), site_buf);
}

} // namespace

void init(const ModAPI* api) {
    init_fast_retry(api);
    locate_imm(api, g_after_music);
    locate_imm(api, g_select_step);
    logf("reselect: %s", reselect_available() ? "ready" : "unavailable");
}

void on_screen(Screen screen) {
    InterlockedExchange(&g_screen, static_cast<long>(screen));
}

void request(int strategy, const char* source) {
    const Config& c = config();

    if (!c.enabled) {
        logf("%s pressed (%s) but enabled=0 - set enabled=1 in modLoaderConfig.ini",
             source, strategy_name(strategy));
        return;
    }

    // The gameplay guard that actually works on this build: projGame::Play
    // stays in target_play_state (11, PlayMusic) for the whole track, and the
    // init-slot hook keeps that value fresh.
    if (c.require_play_state) {
        const int state = sm::play().last_state;
        if (state != c.target_play_state) {
            logf("%s pressed but projGame::Play is in state %d (%s), not %d (%s) - ignored",
                 source, state, sm::play_state_name(state),
                 c.target_play_state, sm::play_state_name(c.target_play_state));
            return;
        }
    }

    // Retrying during the end-of-track sequence (fail/death animation, states
    // 16-20) interrupts it and the game then skips that animation on the next
    // fail - reported and confirmed in a player's log. Only retry while the
    // track is actually being played.
    const int music_state = sm::music().last_state;
    if ((strategy == kQuickDeath || strategy == kReselect) && music_state != c.retry_music_state) {
        logf("%s pressed (%s) but PlayMusic is in state %d, not %d (playing) - ignored",
             source, strategy_name(strategy), music_state, c.retry_music_state);
        return;
    }
    // Back to song select redirects Play to PlaySelect: only valid when the
    // track was started from there. A dan/course (PlayCourseReady), battle or
    // linked-verse track keeps its own flow alive and both screens get drawn
    // on top of each other (reported on a dan).
    if (strategy == kReselect && sm::play().prev_state != kPlaySelectState) {
        logf("%s pressed (%s) but the track was not started from song select "
             "(Play came from %d, %s) - ignored", source, strategy_name(strategy),
             sm::play().prev_state, sm::play_state_name(sm::play().prev_state));
        return;
    }
    if (c.defer_during_fail && music_state >= c.fail_first_state &&
        music_state < c.fail_release_state) {
        if (InterlockedCompareExchange(&g_deferred, strategy, 0) == 0) {
            logf("%s pressed during the end sequence (PlayMusic %d) - retry deferred until "
                 "the animation ends (state %d)", source, music_state, c.fail_release_state);
        }
        return;
    }

    if (c.retry_music_state >= 0 && music_state != c.retry_music_state) {
        logf("%s pressed but PlayMusic is in state %d, not %d (playing) - ignored",
             source, sm::music().last_state, c.retry_music_state);
        return;
    }

    if (c.require_ingame && g_screen != static_cast<long>(Screen::InGame)) {
        logf("%s pressed but current screen is %ld, not InGame (%d) - ignored",
             source, g_screen, static_cast<int>(Screen::InGame));
        return;
    }

    const ULONGLONG now = GetTickCount64();
    if (g_last_exec_ms != 0 && now - g_last_exec_ms < static_cast<ULONGLONG>(c.cooldown_ms)) {
        logf("%s pressed but still within the %dms cooldown - ignored", source, c.cooldown_ms);
        return;
    }

    if (InterlockedCompareExchange(&g_pending, strategy, 0) != 0) {
        logf("%s pressed but a retry is already pending - ignored", source);
        return;
    }

    InterlockedExchange(&g_pending_frames, 0);
    logf("%s pressed: %s requested", source, strategy_name(strategy));
}

void run_pending(const char* site_class, unsigned site_slot) {
    restore_fast_patch();
    restore_reselect_patches();

    if (g_deferred != 0) {
        const Config& c = config();
        const int music_state = sm::music().last_state;
        if (sm::play().last_state != c.target_play_state || music_state < c.fail_first_state) {
            // Left the track (or restarted some other way): drop it.
            InterlockedExchange(&g_deferred, 0);
            logf("deferred retry dropped (Play %d, PlayMusic %d)", sm::play().last_state, music_state);
        } else if (music_state >= c.fail_release_state) {
            // The teardown state was entered after all: the track is over.
            InterlockedExchange(&g_deferred, 0);
            logf("deferred retry dropped: the track was torn down (PlayMusic %d)", music_state);
        }
    }
    if (g_pending == 0) return;

    const Config& c = config();
    if (c.exec_site == ExecSite::Frame) return;

    // Never run the retry from inside the init dispatcher: the retry calls that
    // very function, and re-entering it from its own frame is asking for
    // trouble. The per-frame tick slots are the right place.
    if (site_slot == static_cast<unsigned>(c.init_slot)) return;

    char site[96];
    std::snprintf(site, sizeof(site), "%s slot %u", site_class, site_slot);
    consume(site, /*is_game_thread=*/true);
}

// The end sequence is over and PlayMusic is about to enter its teardown
// state (19): it stops the track's objects and the result is committed right
// after. A restart asked for once that has run plays nothing and ends at once
// with a score of 0 (reported by a tester). The dispatcher has not read the
// state yet: giving it state 0 makes it enter the restart instead, with
// nothing torn down - the same thing S2 does from the playing state.
void on_music_init(void* instance) {
    if (g_deferred == 0) return;
    const Config& c = config();
    int state = -1;
    if (!sm::read_state(instance, &state) || state != c.fail_release_state) return;

    const long strategy = InterlockedExchange(&g_deferred, 0);
    if (strategy != 2 || sm::play().last_state != c.target_play_state) {
        logf("deferred retry dropped (%s, Play %d)", strategy_name(static_cast<int>(strategy)),
             sm::play().last_state);
        return;
    }
    const bool fast = g_fast_site != nullptr &&
                      write_code_byte(g_fast_site, static_cast<std::uint8_t>(c.fast_retry_state));
    if (!sm::write_state(instance, c.target_music_state)) {
        if (fast) write_code_byte(g_fast_site, 0x01);
        logf("deferred retry: could not write the state - the track ends normally");
        return;
    }
    if (fast) {
        g_fast_armed = true;
        g_fast_armed_ms = GetTickCount64();
    }
    g_last_exec_ms = GetTickCount64();
    logf("end animation over: PlayMusic enters state %d instead of the teardown (%d)%s",
         c.target_music_state, state, fast ? ", fast path armed" : "");
}

void on_frame_tick() {
    if (g_pending == 0) return;

    const Config& c = config();

    if (c.exec_site == ExecSite::Frame) {
        consume("on_frame", /*is_game_thread=*/false);
        return;
    }

    const long frames = InterlockedIncrement(&g_pending_frames);
    if (frames < c.fallback_frames) return;

    if (c.exec_site == ExecSite::GameThread) {
        InterlockedExchange(&g_pending, 0);
        InterlockedExchange(&g_pending_frames, 0);
        logf("retry dropped: no game-thread hook fired within %d frames and "
             "exec_site=2 forbids the render thread. The slot-hit lines above say "
             "which slots tick during gameplay - point exec_site or the slots at one.",
             c.fallback_frames);
        return;
    }

    logf("retry: no game-thread hook fired within %d frames, falling back to the "
         "render thread", c.fallback_frames);
    consume("on_frame fallback", /*is_game_thread=*/false);
}

} // namespace qr::retry
