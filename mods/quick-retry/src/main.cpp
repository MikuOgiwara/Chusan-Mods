// quick_retry - restart the running track from a key press.
//
// The mod is three moving parts wired here:
//   trigger  asks for a retry (a key today, the card reader later)
//   sm       anchors on projGame::Play by RTTI name and holds its instance
//   retry    runs the transition, on a game thread when it can
//
// Build:  cmake -B build -G "Visual Studio 17 2022" -A Win32
//         cmake --build build --config Release
// Install: copy build\Release\quick_retry.dll into the game's mods\ folder.
//
// The mod does nothing until enabled=1 in mods\modLoaderConfig.ini.

#include <chusan/modapi.h>

#include <windows.h>

#include <cstddef>

#include "aime_probe.h"
#include "card_reader.h"
#include "config.h"
#include "log.h"
#include "retry.h"
#include "segatools.h"
#include "slider.h"
#include "sm.h"
#include "trigger.h"

namespace {

const ModAPI* g_api = nullptr;

// ModAPI is additive-only: a field is only safe to touch once the running
// loader is large enough to contain it.
#define API_HAS(api, field) \
    ((api)->struct_version >= offsetof(ModAPI, field) + sizeof((api)->field))

const char* ScreenName(Screen screen) {
    switch (screen) {
        case Screen::Attract:          return "Attract";
        case Screen::Login:            return "Login";
        case Screen::SongSelect:       return "SongSelect";
        case Screen::MapSelect:        return "MapSelect";
        case Screen::TicketSelect:     return "TicketSelect";
        case Screen::GameStartOptions: return "GameStartOptions";
        case Screen::Loading:          return "Loading";
        case Screen::InGame:           return "InGame";
        case Screen::ResultScreen:     return "ResultScreen";
        case Screen::EndCredit:        return "EndCredit";
        default:                       return "Unknown";
    }
}

void OnScreenEntered(Screen screen, void*) {
    qr::logf("screen: %s", ScreenName(screen));
    qr::retry::on_screen(screen);
}

void OnFrame(void*, void*) {
    qr::trigger::poll();
    qr::retry::on_frame_tick();
    qr::aime_probe::on_frame();
    qr::slider::on_frame();
}

} // namespace

extern "C" __declspec(dllexport) void ModOnLoad(const ModAPI* api) {
    g_api = api;
    qr::log_init(api);

    qr::logf("loading (loader ModAPI struct_version=%u, SDK build expects %u)",
             api->struct_version, static_cast<unsigned>(sizeof(ModAPI)));

    if (!API_HAS(api, resolve_class_vtable) || !API_HAS(api, get_module_base)) {
        qr::logf("this loader predates resolve_class_vtable/get_module_base - "
                 "quick_retry cannot anchor anything, staying inert");
        return;
    }

    qr::load_config(api);
    qr::retry::init(api);
    // Auto: when segatools emulates the reader with a key, that key is the
    // card. Reading through the game keeps the emulated reader scanning for
    // the whole song, which stutters on such a setup (tester report,
    // 2026-10-03: gone with card_source=1).
    if (qr::config().card_source == 0 && qr::segatools::find_card_key().vk != 0) {
        qr::logf("card: segatools emulates the reader with a key - using that key (card_source=2 forces the reader)");
        qr::use_card_key();
    }
    if (qr::config().card_source != 1) qr::card_reader::init(api);
    qr::trigger::init();

    if (!qr::sm::init(api)) {
        qr::logf("no state machine could be anchored - staying inert");
        return;
    }

    if (!api->on_screen_entered(&OnScreenEntered, nullptr)) {
        qr::logf("on_screen_entered unavailable on this build - the InGame guard "
                 "cannot work, so it is disabled for this session");
        qr::disable_ingame_guard();
    }

    qr::slider::init(api);
    if (qr::config().aime_probe) qr::aime_probe::init(api);

    if (!api->on_frame(&OnFrame, nullptr)) {
        qr::logf("on_frame unavailable on this build - no key polling, staying inert");
        return;
    }

    const qr::Config& c = qr::config();
    if (c.explore) {
        qr::logf("ready in EXPLORE mode: key1=0x%02X runs strategy 1, "
                 "key2=0x%02X strategy 2, key3=0x%02X strategy 3",
                 c.key[0], c.key[1], c.key[2]);
    } else {
        qr::logf("ready: key1=0x%02X runs strategy %d", c.key[0], c.strategy);
    }
    if (!c.enabled) {
        qr::logf("NOTE: enabled=0, so key presses are logged but nothing is driven. "
                 "Set enabled=1 in mods\\modLoaderConfig.ini to arm the mod.");
    }
}
