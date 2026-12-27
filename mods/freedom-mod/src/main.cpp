#include "credit.h"
#include "env.h"
#include "freedom.h"
#include "logic.h"
#include "tracknum.h"
#include "trigger.h"

#include <windows.h>

#include <cstdarg>
#include <cstdio>

namespace fm {

const ModAPI* api = nullptr;

void Log(const char* fmt, ...) {
    char buffer[256];
    va_list args;
    va_start(args, fmt);
    std::vsnprintf(buffer, sizeof(buffer), fmt, args);
    va_end(args);
    if (api) api->log(kModName, buffer);
}

} // namespace fm

// Crashes are logged by the loader (one log for the loader and every mod).
BOOL WINAPI DllMain(HINSTANCE, DWORD reason, void* reserved) {
    if (reason == DLL_PROCESS_DETACH && reserved == nullptr) {
        fm::credit::Restore();
        fm::freedom::Restore();
    }
    return TRUE;
}

extern "C" __declspec(dllexport) void ModOnLoad(const ModAPI* api) {
    fm::api = api;
    fm::Log("loaded");
    if (!fm::freedom::Apply(fm::logic::kTracks)) fm::Log("freedom inactive on this build - see above");
    fm::tracknum::Install(api->get_config_int(fm::kModName, "track_digit_gap", 4));
    const bool dan = api->get_config_int(fm::kModName, "dan", 1) != 0;
    const bool battle = api->get_config_int(fm::kModName, "battle", 1) != 0;
    if (fm::credit::Install(fm::logic::kTracks, dan, battle)) fm::trigger::Install();
}
