#include "trace.h"

#include "sites.h"

#include <windows.h>

#include <cstdint>
#include <cstdio>

namespace fb::trace {

namespace {

constexpr const char* kModName = "fastboot_mod";

struct Traced {
    const char* name;  // RTTI class name
    std::uint32_t state_off = 0;
    std::uintptr_t last_self = 0;
    int last_state = -1;
    DWORD since = 0;
};

Traced g_traced[] = {
    {"projGame::PowerOn"},       {"projGame::PowerOnTest"},     {"projGame::PowerOnLoad"},
    {"projGame::Initialize"},    {"projGame::InitializeMecha"}, {"projGame::InitializeCollab"},
    {"projGame::Advertise"},     {"projGame::Error"},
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

// ms since the process was created
unsigned long SinceStart() {
    FILETIME created, exited, kernel, user, now;
    if (!GetProcessTimes(GetCurrentProcess(), &created, &exited, &kernel, &user)) return 0;
    GetSystemTimeAsFileTime(&now);
    ULARGE_INTEGER a, b;
    a.LowPart = created.dwLowDateTime;
    a.HighPart = created.dwHighDateTime;
    b.LowPart = now.dwLowDateTime;
    b.HighPart = now.dwHighDateTime;
    return static_cast<unsigned long>((b.QuadPart - a.QuadPart) / 10000ULL);
}

void OnInit(RegisterContext& ctx, void* user) {
    auto& t = *static_cast<Traced*>(user);
    int state = -1;
    if (!Read(ctx.ecx + t.state_off, &state, 4)) return;
    if (ctx.ecx == t.last_self && state == t.last_state) return;  // repeated dispatch
    const DWORD now = GetTickCount();
    char msg[200];
    if (ctx.ecx == t.last_self && t.last_state >= 0) {
        std::snprintf(msg, sizeof(msg), "boot %s: %d -> %d (%lu ms in %d) [t=%lu ms]", t.name, t.last_state, state,
                      static_cast<unsigned long>(now - t.since), t.last_state, SinceStart());
    } else {
        std::snprintf(msg, sizeof(msg), "boot %s: start in state %d [t=%lu ms]", t.name, state, SinceStart());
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
            if (!Read(vt + slot * 4, &fn, 4) || !fn || !Read(FollowJumps(fn), code, sizeof(code))) continue;
            found = sites::ParseTick(code, sizeof(code), m);
        }
        std::uint32_t init = 0;
        if (!found || !Read(vt + m.init_slot * 4, &init, 4) || !init) continue;
        t.state_off = m.state_off;
        if (api->install_mid_hook(kModName, init - base, &OnInit, &t)) ++hooked;
    }
    char msg[120];
    std::snprintf(msg, sizeof(msg), "boot tracing on (%d classes hooked) [t=%lu ms]", hooked, SinceStart());
    api->log(kModName, msg);
}

}  // namespace fb::trace
