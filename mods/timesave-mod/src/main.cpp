#include "mapskip.h"
#include "patches.h"
#include "ticket.h"
#include "trace.h"

#include <chusan/modapi.h>

#include <windows.h>

namespace {

constexpr const char* kModName = "timesave_mod";

}  // namespace

BOOL WINAPI DllMain(HINSTANCE, DWORD reason, void* reserved) {
    if (reason == DLL_PROCESS_DETACH && reserved == nullptr) ts::patches::RestoreAll();
    return TRUE;
}

extern "C" __declspec(dllexport) void ModOnLoad(const ModAPI* api) {
    api->log(kModName, "loaded");
    // Every setting read here, unconditionally, so all of them are written to
    // modLoaderConfig.ini with their defaults.
    const bool skip_attention = api->get_config_int(kModName, "skip_attention", 1) != 0;
    const int attention_ms = api->get_config_int(kModName, "attention_ms", 0);
    // Attract intro pages (warning, logos) before a card is accepted.
    const bool skip_attract_intro = api->get_config_int(kModName, "skip_attract_intro", 1) != 0;
    // -1 = ticket screen as usual, 0 = no ticket, else a ticket id (Ticket.xml).
    const int ticket = api->get_config_int(kModName, "ticket", -1);
    // Map progress screen after the result: 0 = as usual, 1 = never shown,
    // 2 = shown, the game's own SKIP button pressed for the player.
    const int skip_map_result = api->get_config_int(kModName, "skip_map_result", 0);
    // Diagnostic: log the result screen's state changes with their durations.
    const bool trace_result = api->get_config_int(kModName, "trace_result", 0) != 0;

    if (!skip_attention) {
        api->log(kModName, "attention screen: off in the config");
    } else if (!ts::patches::ApplyAttention(api, attention_ms)) {
        api->log(kModName, "attention screen: left as is on this build - see above");
    }

    if (!skip_attract_intro) {
        api->log(kModName, "attract intro: off in the config");
    } else {
        ts::patches::ApplyIntroSkip(api);
    }

    if (ticket < 0) {
        api->log(kModName, "ticket screen: off in the config (ticket=-1)");
    } else {
        ts::ticket::Install(api, ticket);
    }

    if (skip_map_result == 1) ts::patches::ApplyMapSkip(api);
    if (skip_map_result == 2 || trace_result) ts::mapskip::Install(api, skip_map_result == 2, trace_result);
    if (trace_result) ts::trace::Install(api);
}
