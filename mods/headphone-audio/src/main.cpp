#include <chusan/code.h>

#include <windows.h>

#include <cstdint>
#include <cstdio>

namespace {

constexpr const char* kModName = "headphone_audio";

// CRI ASR rack API (cdecl). Rack 0 is the default rack the game attaches its
// DspBusSetting to.
using SetBusVolFn = void(__cdecl*)(int rack, const char* bus, float volume);
using GetBusVolFn = void(__cdecl*)(int rack, const char* bus, float* out);
using BypassFn = void(__cdecl*)(int rack, const char* bus, const char* fx, int bypass);

SetBusVolFn g_set_vol = nullptr;
GetBusVolFn g_get_vol = nullptr;
BypassFn g_bypass = nullptr;
const ModAPI* g_api = nullptr;

// Buses of chu.acf whose volume the mod scales; scale < 0 = left alone.
struct Bus {
    const char* name;
    const char* key;
    float scale = -1.f;
    float original = -1.f;  // the game's volume, read once before the first change
};
Bus g_buses[] = {
    {"BGM_Main", "music_percent"},
    {"SE_Main", "se_percent"},
    {"BGM_Sub", "woofer_percent"},
    {"SE_Sub", "woofer_percent"},
};

// The cabinet speaker voicing: SEGA's EQs that make up for the small cabinet speakers.
struct Effect {
    const char* bus;
    const char* fx;
};
const Effect kSpeakerEq[] = {
    {"Phone_2pass", "CRIWARE/32BandsEQ"},
    {"BGM_Main", "CRIWARE/3BandsEQ"},
    {"SE_Main", "CRIWARE/3BandsEQ"},
};
bool g_bypass_eq = true;
bool g_logged = false;
int g_tick = 0;

bool GetVolume(const char* bus, float& out) {
    __try {
        g_get_vol(0, bus, &out);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool SetVolume(const char* bus, float v) {
    __try {
        g_set_vol(0, bus, v);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool Bypass(const char* bus, const char* fx) {
    __try {
        g_bypass(0, bus, fx, 1);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// Once a second: the game may attach its DSP setting again, which restores
// its volumes and effects, so the wanted state is set again.
void __cdecl OnFrame(void*, void*) {
    if (++g_tick < 60) return;
    g_tick = 0;

    bool ready = true;
    for (Bus& b : g_buses) {
        if (b.scale < 0.f) continue;
        if (b.original < 0.f) {
            float v = -1.f;
            if (!GetVolume(b.name, v) || v < 0.f) {
                ready = false;  // sound not initialised yet
                continue;
            }
            b.original = v;
        }
        SetVolume(b.name, b.original * b.scale);
    }
    if (!ready) return;
    if (g_bypass_eq)
        for (const Effect& e : kSpeakerEq) Bypass(e.bus, e.fx);

    if (!g_logged) {
        g_logged = true;
        char line[256];
        int n = std::snprintf(line, sizeof(line), "applied: speaker EQ %s", g_bypass_eq ? "off" : "kept");
        for (const Bus& b : g_buses)
            if (b.scale >= 0.f && n > 0 && n < static_cast<int>(sizeof(line)))
                n += std::snprintf(line + n, sizeof(line) - n, ", %s %.3f -> %.3f", b.name, b.original,
                                   b.original * b.scale);
        g_api->log(kModName, line);
    }
}

int Percent(const char* key, int def) {
    const int v = g_api->get_config_int(kModName, key, def);
    return v < 0 ? 0 : v > 400 ? 400 : v;
}

}  // namespace

// Its changes are made once at start: switched at restart only.
extern "C" __declspec(dllexport) int ModRestartToToggle = 1;

extern "C" __declspec(dllexport) void ModOnLoad(const ModAPI* api) {
    g_api = api;
    if (!api->get_config_int(kModName, "enabled", 1)) return;

    g_set_vol = reinterpret_cast<SetBusVolFn>(chusan::code::site(api, "bus_set_volume"));
    g_get_vol = reinterpret_cast<GetBusVolFn>(chusan::code::site(api, "bus_get_volume"));
    g_bypass = reinterpret_cast<BypassFn>(chusan::code::site(api, "bus_effect_bypass"));
    if (!g_set_vol || !g_get_vol || !g_bypass) {
        api->log(kModName, "CRI ASR functions not found on this build, off");
        return;
    }

    g_bypass_eq = api->get_config_int(kModName, "bypass_speaker_eq", 1) != 0;
    for (Bus& b : g_buses) {
        const int p = Percent(b.key, b.key[0] == 'w' ? 0 : 100);
        b.scale = p == 100 ? -1.f : p / 100.f;  // 100% = the game's own volume, untouched
    }
    if (!api->on_frame(OnFrame, nullptr)) {
        api->log(kModName, "on_frame not available, off");
        return;
    }
    api->log(kModName, "on: cabinet voicing removed for headphones / stereo");
}
