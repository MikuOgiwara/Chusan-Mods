#include "cuts.h"
#include "trace.h"

#include <chusan/modapi.h>

#include <windows.h>

#include <cstdio>

namespace {

constexpr const char* kModName = "fastboot_mod";

}  // namespace

BOOL WINAPI DllMain(HINSTANCE, DWORD, void*) {
    return TRUE;
}

// Its changes are made once at start: switched at restart only.
extern "C" __declspec(dllexport) int ModRestartToToggle = 1;

extern "C" __declspec(dllexport) void ModOnLoad(const ModAPI* api) {
    api->log(kModName, "loaded");
    // Every setting is read unconditionally (here and in cuts::Apply), so all
    // of them are written to modLoaderConfig.ini with their defaults.
    const bool trace_boot = api->get_config_int(kModName, "trace_boot", 0) != 0;

    const int applied = fb::cuts::Apply(api);
    char msg[80];
    std::snprintf(msg, sizeof(msg), "%d boot wait(s) cut", applied);
    api->log(kModName, msg);

    if (trace_boot) fb::trace::Install(api);
}
