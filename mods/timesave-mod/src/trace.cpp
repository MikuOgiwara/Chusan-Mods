#include "trace.h"

#include "sites.h"

#include <chusan/code.h>

#include <windows.h>

#include <cstdint>
#include <cstdio>

namespace ts::trace {

namespace {

constexpr const char* kModName = "timesave_mod";

struct Traced {
    const char* name;      // RTTI class name
    const char* label;     // log label
    std::uint32_t state_off = 0;
    std::uintptr_t last_self = 0;
    int last_state = -1;
    DWORD since = 0;
};

Traced g_traced[] = {
    {"projGame::PlayMusicResult", "MusicResult"},
    {"projView::PlayMusicResultAllObject::Impl", "ResultAll"},
    {"projView::PlayMusicResultScoreObject::Impl", "ResultScore"},
    {"projView::PlayMusicResultMapObject::Impl", "ResultMap"},
    {"projView::PlayMusicResultQuestObject::Impl", "ResultQuest"},
    {"projView::PlayMusicResultWinPointObject::Impl", "ResultWinPoint"},
    {"projView::PlayMusicResultBgObject::Impl", "ResultBg"},
};

const ModAPI* g_api = nullptr;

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

void OnInit(RegisterContext& ctx, void* user) {
    auto& t = *static_cast<Traced*>(user);
    int state = -1;
    if (!Read(ctx.ecx + t.state_off, &state, 4)) return;
    const DWORD now = GetTickCount();
    if (ctx.ecx == t.last_self && state == t.last_state) return;  // repeated dispatch
    char msg[160];
    if (ctx.ecx == t.last_self && t.last_state >= 0) {
        std::snprintf(msg, sizeof(msg), "trace %s: %d -> %d (%lu ms in %d)", t.label, t.last_state, state,
                      static_cast<unsigned long>(now - t.since), t.last_state);
    } else {
        std::snprintf(msg, sizeof(msg), "trace %s: start in state %d (object %08X)", t.label, state,
                      static_cast<unsigned>(ctx.ecx));
    }
    g_api->log(kModName, msg);
    t.last_self = ctx.ecx;
    t.last_state = state;
    t.since = now;
}

}  // namespace

void Install(const ModAPI* api) {
    g_api = api;
    const std::uintptr_t base = api->get_module_base();
    int hooked = 0;
    for (Traced& t : g_traced) {
        const std::uintptr_t vt = api->resolve_class_vtable(t.name);
        if (!vt) continue;
        sites::Machine m;
        bool found = false;
        for (unsigned slot = 0; slot < 12 && !found; ++slot) {
            std::uint32_t fn = 0;
            std::uint8_t code[sites::kTickLength] = {};
            if (!Read(vt + slot * 4, &fn, 4) || !fn || !chusan::code::read_original(api, chusan::code::follow_jumps(api, fn), code, sizeof(code))) continue;
            found = sites::ParseTick(code, sizeof(code), m);
        }
        std::uint32_t init = 0;
        if (!found || !Read(vt + m.init_slot * 4, &init, 4) || !init) continue;
        t.state_off = m.state_off;
        if (api->install_mid_hook(kModName, init - base, &OnInit, &t)) ++hooked;
    }
    char msg[96];
    std::snprintf(msg, sizeof(msg), "trace: result screen tracing on (%d classes hooked)", hooked);
    api->log(kModName, msg);
}

}  // namespace ts::trace
