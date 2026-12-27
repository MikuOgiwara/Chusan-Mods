#include "sites.h"

#include <chusan/code.h>
#include <chusan/modapi.h>

#include <windows.h>

#include <cstdint>
#include <cstdio>

namespace {

constexpr const char* kModName = "resulthold_mod";

const ModAPI* g_api = nullptr;

void Log(const char* fmt, int a = 0, int b = 0) {
    char msg[200];
    std::snprintf(msg, sizeof(msg), fmt, a, b);
    g_api->log(kModName, msg);
}

// The score screen's own timeout, at the two places where the game starts
// its wait step: nothing else changes, the buttons stay as they are.
bool Install(std::uint32_t timeout_ms) {
    using namespace rh::sites;
    std::uintptr_t imm[2] = {};
    for (int i = 0; i < 2; ++i) {
        const TimeoutSite& s = kTimeoutSites[i];
        const std::uintptr_t site = chusan::code::scan_unique(g_api, kModName, s.pattern);
        std::uint8_t code[32] = {};
        if (!site || !chusan::code::read(g_api, site, code, s.length) || !CheckTimeoutSite(s, code, s.length)) {
            Log("score screen timeout %d not found on this build", i + 1);
            return false;
        }
        imm[i] = site + s.imm;
    }
    for (int i = 0; i < 2; ++i) {
        if (!chusan::code::patch(g_api, kModName, i == 0 ? "score screen timeout" : "score screen timeout (skipped count)",
                                 imm[i], &timeout_ms, sizeof(timeout_ms))) {
            Log("score screen timeout %d could not be written", i + 1);
            return false;
        }
    }
    return true;
}

}  // namespace

BOOL WINAPI DllMain(HINSTANCE, DWORD, void*) {
    return TRUE;
}

extern "C" __declspec(dllexport) void ModOnLoad(const ModAPI* api) {
    g_api = api;
    api->log(kModName, "loaded");
    const bool enabled = api->get_config_int(kModName, "enabled", 1) != 0;
    const int seconds = api->get_config_int(kModName, "hold_seconds", 60);
    if (!enabled) {
        api->log(kModName, "off in the config");
        return;
    }
    const std::uint32_t ms = rh::sites::TimeoutFor(seconds);
    if (Install(ms)) {
        Log("on: the score screen waits %d s for the player (the game's own: %d s)", static_cast<int>(ms / 1000),
            static_cast<int>(rh::sites::kGameTimeoutMs / 1000));
    } else {
        api->log(kModName, "left as is on this build - see above");
    }
}
