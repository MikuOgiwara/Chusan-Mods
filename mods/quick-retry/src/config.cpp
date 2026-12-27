#include "config.h"

#include <chusan/modapi.h>

#include <windows.h>

#include <cstdlib>

#include "log.h"

namespace qr {

static Config g_config = {};

static int clamp_int(int value, int low, int high) {
    if (value < low) return low;
    if (value > high) return high;
    return value;
}

namespace {

// Comma-separated slider cell numbers (1..32) -> bit mask.
unsigned parse_cells(const ModAPI* api, const char* key, const char* fallback) {
    char cells[128] = {};
    api->get_config_string(kModName, key, fallback, cells, sizeof(cells));
    unsigned mask = 0;
    for (const char* p = cells; *p;) {
        char* end = nullptr;
        const long n = std::strtol(p, &end, 10);
        if (end == p) { ++p; continue; }
        if (n >= 1 && n <= 32) mask |= 1u << (n - 1);
        p = end;
    }
    return mask;
}

}  // namespace

void load_config(const ModAPI* api) {
    Config& c = g_config;

    // ---- player settings: the only keys written to modLoaderConfig.ini ----
    c.enabled = api->get_config_int(kModName, "enabled", 1) != 0;
    c.key[0] = clamp_int(api->get_config_int(kModName, "retry_key", VK_F5), 0, 0xFE);
    c.death_key = clamp_int(api->get_config_int(kModName, "death_key", VK_F4), 0, 0xFE);
    c.reselect_key = clamp_int(api->get_config_int(kModName, "select_key", VK_F6), 0, 0xFE);
    c.card_source = clamp_int(api->get_config_int(kModName, "card_source", 0), 0, 2);
    c.card_action = clamp_int(api->get_config_int(kModName, "card_action", 0), 0, 2);
    c.select_mask = parse_cells(api, "select_cells", "29,31");
    c.death_mask = parse_cells(api, "death_cells", "1,3");
    c.fast_retry = api->get_config_int(kModName, "fast_retry", 1) != 0;
    const bool debug = api->get_config_int(kModName, "debug", 0) != 0;

    // ---- internals: validated values, not exposed ----
    c.explore = false;
    c.key[1] = c.key[2] = 0;
    c.key_strategy[0] = c.key_strategy[1] = c.key_strategy[2] = 2;
    c.strategy = 2;
    c.cooldown_ms = 2000;
    c.fast_retry_state = 6;
    c.target_play_state = 11;
    c.target_music_state = 0;
    c.state_offset = 0x10;
    c.init_slot = 4;
    c.term_slot = 6;
    c.tick_slot = 7;
    c.exec_site = ExecSite::Auto;
    c.fallback_frames = 30;
    c.require_play_state = true;
    c.retry_music_state = 15;
    // Off: a restart from inside the end sequence (skill / track skip) leaves
    // its screen state behind - FAILED stays displayed, the next end has no
    // animation (tested 2026-10-02). The game only undoes it by unloading.
    c.defer_during_fail = false;
    c.fail_first_state = 16;
    c.fail_release_state = 19;
    c.require_ingame = false;
    c.death_method = 0;
    c.death_music_state = 19;
    c.reselect_play_state = 1;
    c.reselect_method = 1;
    c.reselect_music_state = 19;
    c.card_key = -1;
    c.scan_music_state = 15;
    c.reader_retry_ms = 500;
    c.removal_ms = 1000;
    c.confirm_grace_ms = 1000;
    c.scan_mode = 1;
    c.clean_slate_stop = false;
    c.reader_logic = 1;
    // Restarting the read blocks the game thread 16-46 ms (measured with the
    // loader's perf capture, 2026-10-03: one spike every 30 s, the old value,
    // plus a second one right after). A read is started once per song; this
    // only restarts it if a song goes on for 10 minutes.
    c.mimic_rearm_ms = 600000;
    c.mimic_flag_offset = -1;
    c.require_focus = true;
    c.slider_threshold = 16;
    c.aime_probe = debug;
    c.slider_diag = debug;

    logf("config: enabled=%d keys retry=0x%02X death=0x%02X select=0x%02X card_source=%d "
         "card_action=%d select_cells=0x%08X death_cells=0x%08X fast_retry=%d debug=%d",
         c.enabled ? 1 : 0, c.key[0], c.death_key, c.reselect_key, c.card_source,
         c.card_action, c.select_mask, c.death_mask, c.fast_retry ? 1 : 0, debug ? 1 : 0);
}

const Config& config() {
    return g_config;
}

void disable_ingame_guard() {
    g_config.require_ingame = false;
}

void use_card_key() {
    g_config.card_source = 1;
}

} // namespace qr
