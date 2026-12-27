#include "fit.h"

#include <chusan/code.h>
#include <chusan/modapi.h>

#include <d3d9.h>
#include <windows.h>

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace {

constexpr const char* kModName = "screenfit_mod";
constexpr const char* kPlayMusicClass = "projGame::PlayMusic";

constexpr int kSetVsConstFSlot = 94;  // IDirect3DDevice9::SetVertexShaderConstantF
constexpr UINT kMaxFloats = 512;

const ModAPI* g_api = nullptr;
sf::Settings g_settings;
sf::Fit g_fit;
bool g_everywhere = false;

std::atomic<bool> g_patched{false};
void* g_orig_set_vs_const_f = nullptr;

// frames, counted at Present; the track's own per-frame function stamps the last one it ran in
std::uint32_t g_frame = 0;
std::uint32_t g_track_frame = 0;
bool g_track_seen = false;

void Logf(const char* fmt, ...) {
    char msg[256];
    va_list ap;
    va_start(ap, fmt);
    std::vsnprintf(msg, sizeof(msg), fmt, ap);
    va_end(ap);
    g_api->log(kModName, msg);
}

bool InTrack() {
    return g_track_seen && g_frame - g_track_frame <= 1;
}

void OnTrackFrame(RegisterContext&, void*) {
    g_track_frame = g_frame;
    g_track_seen = true;
}

HRESULT STDMETHODCALLTYPE SetVsConstFHook(IDirect3DDevice9* device, UINT start_register, const float* data,
                                          UINT vector4_count) {
    using Fn = HRESULT(STDMETHODCALLTYPE*)(IDirect3DDevice9*, UINT, const float*, UINT);
    const Fn original = reinterpret_cast<Fn>(g_orig_set_vs_const_f);
    const UINT float_count = vector4_count * 4;
    if (!data || float_count < 16 || float_count > kMaxFloats || g_fit.identity() || !(g_everywhere || InTrack()))
        return original(device, start_register, data, vector4_count);

    float changed[kMaxFloats];
    bool any = false;
    for (UINT block = 0; block + 16 <= float_count; block += 16) {
        if (!sf::LooksLikeCamera(data + block)) continue;
        if (!any) std::memcpy(changed, data, float_count * sizeof(float));
        sf::Apply(changed + block, g_fit);
        any = true;
    }
    return original(device, start_register, any ? changed : data, vector4_count);
}

void PatchDevice(IDirect3DDevice9* device) {
    if (g_patched.exchange(true)) return;
    void** vtbl = *reinterpret_cast<void***>(device);
    DWORD old_protect = 0;
    if (!VirtualProtect(&vtbl[kSetVsConstFSlot], sizeof(void*), PAGE_READWRITE, &old_protect)) {
        g_api->log(kModName, "the display device could not be hooked");
        return;
    }
    g_orig_set_vs_const_f = vtbl[kSetVsConstFSlot];
    vtbl[kSetVsConstFSlot] = reinterpret_cast<void*>(&SetVsConstFHook);
    VirtualProtect(&vtbl[kSetVsConstFSlot], sizeof(void*), old_protect, &old_protect);
}

void LogFit(const char* what) {
    Logf("%s: field width x%.2f, height x%.2f, moved up by %.1f%% of the screen (width_percent=%d height_percent=%d "
         "shift_percent=%d)",
         what, g_fit.sx, g_fit.sy, g_fit.oy * 50.0f, static_cast<int>(g_fit.sx * 100.0f + 0.5f),
         static_cast<int>(g_fit.sy * 100.0f + 0.5f), g_settings.shift_percent);
}

void OnFrame(void* device, void*) {
    ++g_frame;
    PatchDevice(static_cast<IDirect3DDevice9*>(device));
}

// The track's per-frame function, found by shape among the first slots of the class.
std::uintptr_t FindTrackFrame() {
    using namespace chusan;
    const std::uintptr_t vtable = g_api->resolve_class_vtable(kPlayMusicClass);
    const std::uintptr_t base = g_api->get_module_base();
    for (std::uint32_t slot = 0; vtable && slot < sf::kMaxSlots; ++slot) {
        const std::uint32_t entry = code::read<std::uint32_t>(g_api, vtable + slot * 4);
        if (entry < base) break;
        const std::uintptr_t fn = code::follow_jumps(g_api, entry);
        std::uint8_t bytes[sf::kFrameLength] = {};
        if (code::read(g_api, fn, bytes, sizeof(bytes)) && sf::CheckFrameSite(bytes, sizeof(bytes))) return fn;
    }
    return 0;
}

}  // namespace

extern "C" __declspec(dllexport) void ModOnLoad(const ModAPI* api) {
    g_api = api;
    api->log(kModName, "loaded");
    const bool enabled = api->get_config_int(kModName, "enabled", 1) != 0;
    char inches[32] = {};
    api->get_config_string(kModName, "screen_inches", "32", inches, sizeof(inches));
    for (char* p = inches; *p; ++p)
        if (*p == ',') *p = '.';
    g_settings.screen_inches = static_cast<float>(std::atof(inches));
    if (g_settings.screen_inches <= 0.0f) g_settings.screen_inches = sf::kDesignInches;
    g_settings.width_percent = api->get_config_int(kModName, "width_percent", 0);
    g_settings.height_percent = api->get_config_int(kModName, "height_percent", 100);
    g_settings.anchor_percent = api->get_config_int(kModName, "anchor_percent", 0);
    g_settings.shift_percent = api->get_config_int(kModName, "shift_percent", 0);
    g_everywhere = api->get_config_int(kModName, "everywhere", 0) != 0;
    if (!enabled) {
        api->log(kModName, "off in the config");
        return;
    }
    g_fit = sf::MakeFit(g_settings);

    if (!g_everywhere) {
        const std::uintptr_t fn = FindTrackFrame();
        if (!fn || !api->install_mid_hook(kModName, fn - api->get_module_base(), &OnTrackFrame, nullptr)) {
            api->log(kModName, "the track's per-frame function was not found on this build: nothing changed "
                               "(everywhere=1 applies the change without it)");
            return;
        }
    }
    if (!api->on_frame(&OnFrame, nullptr)) {
        api->log(kModName, "on_frame unavailable on this loader: nothing changed");
        return;
    }
    LogFit(g_fit.identity() ? "on, nothing to change (screen_inches=32)" : "on");
}
