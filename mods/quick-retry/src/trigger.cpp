#include "trigger.h"

#include <windows.h>

#include <cstdio>

#include "config.h"
#include "card_reader.h"
#include "log.h"
#include "retry.h"
#include "segatools.h"
#include "slider.h"

namespace qr::trigger {

namespace {

bool g_was_down[3] = {false, false, false};
bool g_card_was_down = false;
bool g_death_was_down = false;
bool g_reselect_was_down = false;

int action_strategy(int action) {
    switch (action) {
        case 1:  return retry::kQuickDeath;
        case 2:  return retry::kReselect;
        default: return config().strategy;
    }
}
int g_card_vk = 0;

// GetAsyncKeyState is system-wide: without this, Enter typed in any other
// window during a song would restart it.
bool game_has_focus() {
    HWND foreground = GetForegroundWindow();
    if (!foreground) return false;
    DWORD pid = 0;
    GetWindowThreadProcessId(foreground, &pid);
    return pid == GetCurrentProcessId();
}

bool is_down(int vk) {
    return (GetAsyncKeyState(vk) & 0x8000) != 0;
}

} // namespace

void init() {
    const Config& c = config();

    // One card source at a time (see Config::card_source).
    if (c.card_source == 2 || (c.card_source == 0 && card_reader::available())) {
        logf("card: using the reader through the game - card key disabled");
        return;
    }
    if (c.card_source == 0) logf("card: reader unavailable - falling back to the segatools key");

    if (c.card_key == 0) {
        logf("card: disabled by card_key=0");
        return;
    }
    if (c.card_key > 0) {
        g_card_vk = c.card_key;
        logf("card: key 0x%02X forced by card_key", g_card_vk);
        return;
    }

    const segatools::CardKey key = segatools::find_card_key();
    g_card_vk = key.vk;
    if (g_card_vk == 0) logf("card: %s", key.reason);
}

int card_vk() {
    return g_card_vk;
}

int card_strategy() {
    const Config& c = config();
    const std::uint32_t held = slider::pressed_mask();
    if (c.death_mask != 0 && held == c.death_mask) {
        logf("card: death cells held -> quick death");
        return retry::kQuickDeath;
    }
    if (c.select_mask != 0 && held == c.select_mask) {
        logf("card: select cells held -> back to song select");
        return retry::kReselect;
    }
    return action_strategy(c.card_action);
}

void poll() {
    const Config& c = config();

    // Keys held while the game is in the background are ignored, and their
    // state is still tracked so that switching back to the game with a key
    // already down does not count as a fresh press.
    const bool focused = !c.require_focus || game_has_focus();

    // Outside explore mode only the first key is live, bound to the configured
    // strategy. In explore mode each key runs the strategy named in the config.
    const int key_count = c.explore ? 3 : 1;

    for (int i = 0; i < key_count; ++i) {
        const int vk = c.key[i];
        if (vk <= 0) continue;

        const bool down = is_down(vk);
        if (down && !g_was_down[i] && focused) {
            const int strategy = c.explore ? c.key_strategy[i] : c.strategy;

            char source[32];
            std::snprintf(source, sizeof(source), "key%d (0x%02X)", i + 1, vk);
            retry::request(strategy, source);
        }
        g_was_down[i] = down;
    }

    if (!c.explore && c.death_key > 0) {
        const bool down = is_down(c.death_key);
        if (down && !g_death_was_down && focused) {
            char source[32];
            std::snprintf(source, sizeof(source), "death key (0x%02X)", c.death_key);
            retry::request(retry::kQuickDeath, source);
        }
        g_death_was_down = down;
    }

    if (!c.explore && c.reselect_key > 0) {
        const bool down = is_down(c.reselect_key);
        if (down && !g_reselect_was_down && focused) {
            char source[32];
            std::snprintf(source, sizeof(source), "reselect key (0x%02X)", c.reselect_key);
            retry::request(retry::kReselect, source);
        }
        g_reselect_was_down = down;
    }

    if (g_card_vk > 0) {
        const bool down = is_down(g_card_vk);
        if (down && !g_card_was_down && focused) {
            char source[32];
            std::snprintf(source, sizeof(source), "card (key 0x%02X)", g_card_vk);
            retry::request(card_strategy(), source);
        }
        g_card_was_down = down;
    }
}

} // namespace qr::trigger
