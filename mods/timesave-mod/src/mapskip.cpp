#include "mapskip.h"

#include "sites.h"

#include <windows.h>

#include <cstdint>
#include <cstdio>
#include <cstring>

namespace ts::mapskip {

namespace {

constexpr const char* kModName = "timesave_mod";

using SkipFn = bool(__thiscall*)(void*);
using TimerResetFn = void(__thiscall*)(void*);

const ModAPI* g_api = nullptr;
bool g_skip = false;
bool g_trace = false;

sites::MapUpdateSite g_update;
sites::MapSkipHandler g_handler;
std::uint32_t g_current_off = 0;  // current step, inside a sequencer
SkipFn g_on_skip = nullptr;
TimerResetFn g_timer_reset = nullptr;

std::uintptr_t g_last_self = 0;
int g_last_step = -1;
DWORD g_since = 0;
DWORD g_started = 0;
int g_presses = 0;

void Log(const char* fmt, int a = 0, int b = 0, int c = 0) {
    char msg[200];
    std::snprintf(msg, sizeof(msg), fmt, a, b, c);
    g_api->log(kModName, msg);
}

bool Read(std::uintptr_t va, void* out, std::size_t n) {
    return g_api->read_memory(reinterpret_cast<const void*>(va), out, static_cast<std::uint32_t>(n));
}

std::uintptr_t FollowJumps(std::uintptr_t va) {
    for (int i = 0; i < 8; ++i) {
        std::uint8_t op = 0;
        std::int32_t rel = 0;
        if (!Read(va, &op, 1) || op != 0xE9 || !Read(va + 1, &rel, 4)) return va;
        va = va + 5 + static_cast<std::uintptr_t>(rel);
    }
    return va;
}

std::uintptr_t CallTarget(std::uintptr_t call) {
    std::int32_t rel = 0;
    if (!Read(call + 1, &rel, 4)) return 0;
    return FollowJumps(call + 5 + static_cast<std::uintptr_t>(rel));
}

// Per frame while the screen handles its buttons, esi = Impl.
void OnUpdate(RegisterContext& ctx, void*) {
    const std::uintptr_t self = ctx.esi;
    int step = -1;
    if (!Read(self + g_update.steps_off + g_current_off, &step, 4)) return;
    const DWORD now = GetTickCount();
    if (self != g_last_self) {
        g_last_self = self;
        g_last_step = -1;
        g_started = now;
        g_presses = 0;
    }
    if (step != g_last_step) {
        if (g_trace) {
            if (g_last_step < 0) {
                Log("map result: start in step %d", step);
            } else {
                Log("map result: step %d -> %d (%d ms)", g_last_step, step, static_cast<int>(now - g_since));
            }
        }
        g_last_step = step;
        g_since = now;
    }
    if (!g_skip) return;
    std::uint8_t enabled = 0, pressed = 0;
    if (!Read(self + g_handler.enabled_off, &enabled, 1) || !Read(self + g_handler.pressed_off, &pressed, 1)) return;
    if (enabled != 1 || pressed != 0) return;
    // The game's own press: no wait for the button's delay, then its handler.
    g_timer_reset(reinterpret_cast<void*>(self + g_handler.debounce_off));
    if (g_on_skip(reinterpret_cast<void*>(self))) {
        ++g_presses;
        if (g_trace) Log("map result: skip pressed in step %d (%d ms after the screen opened)", step,
                         static_cast<int>(now - g_started));
    }
}

template <std::size_t N> bool UniqueSite(const char* pattern, std::uint8_t (&code)[N], std::uintptr_t& site) {
    const std::uintptr_t rva = g_api->scan_pattern(kModName, pattern, 0);
    if (!rva || g_api->scan_pattern(kModName, pattern, rva + 1)) return false;
    site = g_api->get_module_base() + rva;
    return Read(site, code, N);
}

}  // namespace

bool Install(const ModAPI* api, bool skip, bool trace) {
    g_api = api;
    g_skip = skip;
    g_trace = trace;

    std::uint8_t update[sites::kMapUpdateLength] = {}, press[sites::kMapPressLength + 4] = {};
    std::uint8_t handler[sites::kMapSkipHandlerLength] = {}, getter[4] = {};
    std::uintptr_t update_va = 0, press_va = 0;
    if (!UniqueSite(sites::kMapUpdatePattern, update, update_va) || !sites::ParseMapUpdateSite(update, sizeof(update), g_update) ||
        !UniqueSite(sites::kMapPressPattern, press, press_va) || !sites::ParseMapPressSite(press, sizeof(press))) {
        Log("map result: screen code not found on this build - left as is");
        return false;
    }
    // the press site belongs to the same update function
    if (press_va < update_va || press_va - update_va > 0x400) {
        Log("map result: skip press is not in the screen's update - left as is");
        return false;
    }
    const std::uintptr_t get = CallTarget(update_va + g_update.steps_get_call);
    const std::uintptr_t on_skip = CallTarget(press_va + sites::kMapPressCall);
    if (!get || get != CallTarget(update_va + g_update.outer_get_call) || !Read(get, getter, sizeof(getter)) ||
        !sites::ParseStepGetter(getter, sizeof(getter), g_current_off) || !on_skip ||
        !Read(on_skip, handler, sizeof(handler)) || !sites::ParseMapSkipHandler(handler, sizeof(handler), g_handler) ||
        g_handler.enabled_off != g_update.enabled_off) {
        Log("map result: skip handler has an unexpected shape - left as is");
        return false;
    }
    const std::uintptr_t reset = CallTarget(on_skip + g_handler.reset_call);
    if (!reset) return false;
    g_on_skip = reinterpret_cast<SkipFn>(on_skip);
    g_timer_reset = reinterpret_cast<TimerResetFn>(reset);
    if (!api->install_mid_hook(kModName, update_va + g_update.hook - api->get_module_base(), &OnUpdate, nullptr)) {
        Log("map result: hook failed");
        return false;
    }
    Log(skip ? "map result: the game's SKIP button is pressed automatically (trace %d)"
             : "map result: step tracing only (trace %d)", trace ? 1 : 0);
    return true;
}

}  // namespace ts::mapskip
