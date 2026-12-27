#include "card_reader.h"

#include <chusan/aime.h>
#include <chusan/modapi.h>

#include <windows.h>

#include <cstddef>
#include <cstdint>

#include "aime_probe.h"
#include "config.h"
#include "log.h"
#include "retry.h"
#include "segatools.h"
#include "sm.h"
#include "trigger.h"

namespace qr::card_reader {

namespace {

const ModAPI* g_api = nullptr;
bool g_available = false;

// Reader cycle, game thread only.
bool g_armed_this_song = false;  // clean-slate stop done since entering the song
bool g_we_started = false;       // a read we started is in flight
bool g_need_removal = false;     // a card triggered a retry and may still be on the reader
bool g_removal_logged = false;
bool g_logged_first_read = false;
ULONGLONG g_last_start_ms = 0;
ULONGLONG g_scan_started_ms = 0;

// Diagnostics: is the read actually progressing, or stuck as a posted command?
long g_starts = 0;
bool g_last_scanning = false;
int g_last_confirm = 0;
ULONGLONG g_read_ended_ms = 0;  // 0 = the read is still in flight

// Diagnostics only - never drive anything from these.
int g_diag_key = 0;                 // segatools scan key, when the reader is emulated
bool g_diag_key_down = false;
std::uintptr_t g_ctrl_valid_result = 0;
std::uintptr_t g_ctrl_is_busy = 0;
int g_diag_valid = -1;
int g_diag_busy = -1;
bool g_stuck_logged = false;
constexpr ULONGLONG kStuckMs = 10000;  // the game's own read window is ~5 s

// ---------------------------------------------------------------- guarded calls

// chusan::aime jumps straight into game code. Guard each call so a fault only
// takes the reader down, not the whole mod.
// mode 1 is exactly start_scan (login's beginScan(1,1,1)); mode 0 selects the
// other AimeCommand value. Both go through AimeAccess, as the SDK requires.
bool guarded_start(int mode, bool* out) {
    __try {
        *out = mode == 1 ? chusan::aime::start_scan(g_api)
                         : chusan::aime::begin_scan(g_api, static_cast<std::uint8_t>(mode), 1, 1);
        return true;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

int g_current_mode = 1;

// scan_mode 2 alternates 1, 0, 1, 0... to compare both in one run.
int mode_for_next_read(long read_number) {
    const int configured = config().scan_mode;
    if (configured != 2) return configured;
    return (read_number % 2) == 1 ? 1 : 0;
}
bool guarded_confirm(int* out) {
    __try { *out = chusan::aime::confirm(g_api); return true; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
bool guarded_is_scanning(bool* out) {
    __try { *out = chusan::aime::is_scanning(g_api); return true; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
bool guarded_stop() {
    __try { chusan::aime::stop_scan(g_api); return true; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
bool guarded_available(bool* out) {
    __try { *out = chusan::aime::available(g_api); return true; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

// Read-only queries at the AimeCtrl level: does the layer below see a card
// that confirm() does not report?
bool guarded_ctrl_query(std::uintptr_t fn, void* ctrl, bool* out) {
    __try { *out = chusan::call_at<bool>(fn, ctrl, 0u); return true; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

void diag_tick(ULONGLONG now) {
    if (g_diag_key > 0) {
        const bool down = (GetAsyncKeyState(g_diag_key) & 0x8000) != 0;
        if (down != g_diag_key_down) {
            logf("card reader diag: scan key %s (read #%ld in flight=%d, %llums into it)",
                 down ? "DOWN" : "UP", g_starts, g_we_started ? 1 : 0,
                 g_we_started ? now - g_scan_started_ms : 0ull);
            g_diag_key_down = down;
        }
    }

    void* ctrl = aime_probe::aime_ctrl_instance();
    if (!ctrl || !g_ctrl_valid_result || !g_ctrl_is_busy) return;

    bool valid = false, busy = false;
    if (!guarded_ctrl_query(g_ctrl_valid_result, ctrl, &valid) ||
        !guarded_ctrl_query(g_ctrl_is_busy, ctrl, &busy)) {
        logf("card reader diag: AimeCtrl query faulted - diagnostics off");
        g_ctrl_valid_result = 0;
        return;
    }
    if ((valid ? 1 : 0) != g_diag_valid || (busy ? 1 : 0) != g_diag_busy) {
        logf("card reader diag: AimeCtrl validResult=%d isBusy=%d (read #%ld, %llums into it)",
             valid ? 1 : 0, busy ? 1 : 0, g_starts,
             g_we_started ? now - g_scan_started_ms : 0ull);
        g_diag_valid = valid ? 1 : 0;
        g_diag_busy = busy ? 1 : 0;
    }
}

void fail(const char* what) {
    logf("card reader: %s FAULTED (caught) - reader disabled for this session", what);
    g_available = false;
    g_we_started = false;
}

// ---------------------------------------------------------------- cycle

void stop(const char* why) {
    if (!g_we_started) return;
    g_we_started = false;
    if (!guarded_stop()) {
        fail("stop_scan");
        return;
    }
    logf("card reader: read stopped (%s)", why);
}

bool in_song() {
    const Config& c = config();
    return sm::play().last_state == c.target_play_state &&
           sm::music().last_state == c.scan_music_state;
}

void on_card(int confirm) {
    stop("card detected");

    if (g_need_removal) {
        // The card that triggered the last retry is still on the reader.
        if (!g_removal_logged) {
            logf("card reader: card still on the reader - lift it to arm the next retry");
            g_removal_logged = true;
        }
        return;
    }

    g_need_removal = true;
    g_removal_logged = false;
    logf("card reader: card detected (confirm=%d) on a mode %d read", confirm, g_current_mode);
    retry::request(trigger::card_strategy(), "card (reader)");
}

void note_empty_time(ULONGLONG now) {
    if (g_need_removal && now - g_scan_started_ms >= static_cast<ULONGLONG>(config().removal_ms)) {
        g_need_removal = false;
        logf("card reader: card removed - next card will restart the song");
    }
}

// The SDK does not check what the two instruction recipes point at; a wrong
// match would turn their immediate into a wild pointer. Check the opcodes once.
bool instance_recipes_look_right() {
    const std::uintptr_t slot_insn = g_api->resolve_recipe("system_instance_insn");
    const std::uintptr_t off_insn = g_api->resolve_recipe("aime_access_offset_insn");
    std::uint8_t mov[1] = {};
    std::uint8_t add[2] = {};
    return slot_insn && off_insn &&
           g_api->read_memory(reinterpret_cast<const void*>(slot_insn), mov, sizeof(mov)) &&
           g_api->read_memory(reinterpret_cast<const void*>(off_insn), add, sizeof(add)) &&
           mov[0] == 0xA3 &&                   // mov [imm32], eax
           add[0] == 0x81 && add[1] == 0xC1;   // add ecx, imm32
}

} // namespace

bool init(const ModAPI* api) {
    g_api = api;

    const std::size_t needed = offsetof(ModAPI, resolve_recipe) + sizeof(api->resolve_recipe);
    if (api->struct_version < needed) {
        logf("card reader: loader struct_version=%u has no resolve_recipe (needs %u) - "
             "reader unavailable", api->struct_version, static_cast<unsigned>(needed));
        return false;
    }

    static const char* const kRecipes[] = {
        "aime_begin_scan", "aime_get_confirm", "aime_is_scanning", "aime_stop_scan",
        "system_instance_insn", "aime_access_offset_insn",
    };
    bool all = true;
    for (const char* name : kRecipes) {
        if (api->resolve_recipe(name) == 0) {
            logf("card reader: recipe \"%s\" unresolved", name);
            all = false;
        }
    }

    if (all && !instance_recipes_look_right()) {
        logf("card reader: instance recipes do not point at the expected instructions");
        all = false;
    }

    g_available = all;
    logf("card reader: %s", g_available ? "available" : "unavailable");

    if (g_available) {
        const segatools::CardKey key = segatools::find_card_key();
        g_diag_key = key.vk;
        g_ctrl_valid_result = api->resolve_recipe("aime_ctrl_valid_result");
        g_ctrl_is_busy = api->resolve_recipe("aime_ctrl_is_busy");
        logf("card reader diag: scan key 0x%02X, AimeCtrl queries %s (needs aime_probe=1)",
             g_diag_key, (g_ctrl_valid_result && g_ctrl_is_busy) ? "ready" : "unavailable");
    }
    return g_available;
}

bool available() {
    return g_available;
}

// Login-faithful loop. projGame::Entry's WaitAimeInLoop update does nothing
// until AimeAccess+0x00 == 1, then: !isScanning -> card, else getConfirm() != 0
// -> card (research/investigations/2026-09-26-aime-confirm-path-research.md).
// While waiting it never calls into the reader; measured: our per-frame calls
// coincided with reads ending after ~2 s where login's stay armed.
namespace {

void* g_mimic_access = nullptr;
bool g_mimic_armed = false;
ULONGLONG g_mimic_started_ms = 0;
int g_mimic_last_byte0 = -1;

bool read_access_byte0(int* out) {
    const int forced = config().mimic_flag_offset;
    if (forced < 0) {
        *out = chusan::aime::login_flag(g_api);
        return *out >= 0;
    }
    std::uint8_t b = 0;
    if (!g_api->read_memory(static_cast<const std::uint8_t*>(g_mimic_access) + forced, &b, 1)) return false;
    *out = b;
    return true;
}

void mimic_start(ULONGLONG now) {
    bool started = false;
    if (!guarded_start(1, &started)) {
        fail("start_scan");
        return;
    }
    g_mimic_armed = started;
    g_mimic_started_ms = now;
    ++g_starts;
    logf("card reader (login mode): read #%ld %s", g_starts, started ? "started" : "refused (busy)");
}

void mimic_tick() {
    const Config& c = config();
    const ULONGLONG now = GetTickCount64();

    if (!g_mimic_access) {
        g_mimic_access = chusan::aime::instance(g_api);
        if (!g_mimic_access) return;
    }

    if (g_diag_key > 0) {
        const bool down = (GetAsyncKeyState(g_diag_key) & 0x8000) != 0;
        if (down != g_diag_key_down) {
            logf("card reader diag: scan key %s (%llums into read #%ld)", down ? "DOWN" : "UP",
                 g_mimic_armed ? now - g_mimic_started_ms : 0ull, g_starts);
            g_diag_key_down = down;
        }
    }

    if (!g_mimic_armed) {
        if (now - g_last_start_ms >= static_cast<ULONGLONG>(c.reader_retry_ms)) {
            g_last_start_ms = now;
            mimic_start(now);
        }
        return;
    }

    int byte0 = 0;
    if (!read_access_byte0(&byte0)) return;
    if (byte0 != g_mimic_last_byte0) {
        logf("card reader (login mode): AimeAccess+0x%X %d -> %d, %llums into read #%ld",
             config().mimic_flag_offset >= 0 ? static_cast<unsigned>(config().mimic_flag_offset)
                                             : chusan::aime::login_flag_offset(g_api), g_mimic_last_byte0, byte0, now - g_mimic_started_ms, g_starts);
        g_mimic_last_byte0 = byte0;
    }

    if (byte0 != 1) {
        if (g_need_removal && now - g_mimic_started_ms >= static_cast<ULONGLONG>(c.removal_ms)) {
            g_need_removal = false;
            logf("card reader: card removed - next card will restart the song");
        }
        if (now - g_mimic_started_ms >= static_cast<ULONGLONG>(c.mimic_rearm_ms)) {
            logf("card reader (login mode): no card after %llums - re-arming",
                 now - g_mimic_started_ms);
            g_mimic_armed = false;
        }
        return;
    }

    bool scanning = false;
    if (!guarded_is_scanning(&scanning)) {
        fail("is_scanning");
        return;
    }
    int confirm = 0;
    if (scanning && !guarded_confirm(&confirm)) {
        fail("confirm");
        return;
    }
    if (scanning && confirm == 0) return;

    logf("card reader (login mode): card path taken (isScanning=%d confirm=%d) %llums into read #%ld",
         scanning ? 1 : 0, confirm, now - g_mimic_started_ms, g_starts);
    g_mimic_armed = false;
    g_we_started = true;  // so stop() below really stops
    on_card(confirm);
}

} // namespace

void on_game_tick() {
    if (!g_available) return;

    if (!in_song()) {
        // Leaving the song (or reloading it after a retry): hand the reader
        // back clean, so the next login finds it the way it expects.
        if (g_mimic_armed) {
            g_mimic_armed = false;
            g_we_started = true;
        }
        g_mimic_last_byte0 = -1;
        stop("not playing");
        g_armed_this_song = false;
        return;
    }

    bool ready = false;
    if (!guarded_available(&ready)) {
        fail("instance");
        return;
    }
    if (!ready) return;  // System singleton not up yet - retry next frame

    if (config().reader_logic == 1) {
        mimic_tick();
        return;
    }

    const Config& c = config();
    const ULONGLONG now = GetTickCount64();

    diag_tick(now);

    if (!g_armed_this_song) {
        // No clean-slate stop_scan here: measured on Mate, it made the next
        // beginScan take another branch (an internal stopScan from inside
        // beginScan) that the login never takes. The reader is idle during a
        // song anyway (nothing in gameplay calls stopScan/cancel).
        if (config().clean_slate_stop && !guarded_stop()) {
            fail("stop_scan");
            return;
        }
        g_armed_this_song = true;
    }

    if (g_we_started) {
        int confirm = 0;
        if (!guarded_confirm(&confirm)) {
            fail("confirm");
            return;
        }
        if (confirm != g_last_confirm) {
            logf("card reader: confirm %d -> %d, %llums into read #%ld",
                 g_last_confirm, confirm, now - g_scan_started_ms, g_starts);
            g_last_confirm = confirm;
        }
        if (confirm != 0) {
            g_read_ended_ms = 0;
            on_card(confirm);
            return;
        }

        // A read running this long without a card means the reader is empty.
        note_empty_time(now);

        bool scanning = false;
        if (!guarded_is_scanning(&scanning)) {
            fail("is_scanning");
            return;
        }
        if (scanning != g_last_scanning) {
            logf("card reader: is_scanning %d -> %d, %llums into read #%ld",
                 g_last_scanning ? 1 : 0, scanning ? 1 : 0, now - g_scan_started_ms, g_starts);
            g_last_scanning = scanning;
        }
        if (scanning) {
            g_read_ended_ms = 0;
            if (!g_stuck_logged && now - g_scan_started_ms >= kStuckMs) {
                logf("card reader: read #%ld still in flight after %llums with no card - "
                     "longer than the game's own ~5 s window; the reader command may not "
                     "be progressing during a song", g_starts, now - g_scan_started_ms);
                g_stuck_logged = true;
            }
            return;
        }

        // The read is over. The detected card may only be published a frame or
        // more later, and starting the next read would wipe it - so keep
        // polling confirm() for a grace period before moving on.
        if (g_read_ended_ms == 0) {
            g_read_ended_ms = now;
            return;
        }
        if (now - g_read_ended_ms < static_cast<ULONGLONG>(c.confirm_grace_ms)) return;

        if (g_starts <= 40 || (g_starts % 20) == 0) {
            logf("card reader: read #%ld (mode %d) ended after %llums, no card within the "
                 "%dms grace", g_starts, g_current_mode, g_read_ended_ms - g_scan_started_ms,
                 c.confirm_grace_ms);
        }
        g_read_ended_ms = 0;
        g_we_started = false;
    }

    if (now - g_last_start_ms < static_cast<ULONGLONG>(c.reader_retry_ms)) return;
    g_last_start_ms = now;

    const int mode = mode_for_next_read(g_starts + 1);
    bool started = false;
    if (!guarded_start(mode, &started)) {
        fail("start_scan");
        return;
    }
    if (!started) {
        static long refusals = 0;
        if (++refusals <= 3 || (refusals % 100) == 0) {
            logf("card reader: start in mode %d returned false (#%ld) - reader busy", mode, refusals);
        }
        return;
    }

    g_we_started = true;
    g_scan_started_ms = now;
    g_read_ended_ms = 0;
    g_current_mode = mode;
    ++g_starts;

    // Right after a successful start, is_scanning should already be true.
    bool scanning_now = false;
    guarded_is_scanning(&scanning_now);
    g_last_scanning = scanning_now;

    if (!g_logged_first_read) {
        logf("card reader: first read started, mode %d (is_scanning=%d) - the reader LED "
             "should now blink", mode, scanning_now ? 1 : 0);
        g_logged_first_read = true;
    } else if (g_starts <= 40 || (g_starts % 20) == 0) {
        logf("card reader: read #%ld started, mode %d (is_scanning=%d)", g_starts, mode,
             scanning_now ? 1 : 0);
    }
}

} // namespace qr::card_reader
