#include "sites.h"

#include <chusan/gameplay.h>
#include <chusan/modapi.h>

#include <windows.h>

#include <cstdint>
#include <cstdio>

namespace {

constexpr const char* kModName = "autoretry_mod";
constexpr const char* kPlayMusicClass = "projGame::PlayMusic";

// PlayMusic state ids: 0 = (re)start of the track, 1 = first of the intro
// waits that follow it, 6 = the game's own restart path, which skips them.
constexpr std::uint32_t kStartState = 0;
constexpr std::uint32_t kIntroState = 1;
constexpr std::uint32_t kFastState = 6;

using DataFn = std::uintptr_t(__thiscall*)(void* holder_value);
using BoolFn = bool(__thiscall*)(void* self);

const ModAPI* g_api = nullptr;
bool g_trace = false;
bool g_fast = true;
int g_limit = 0;

// derived from the game's code at load
chusan::gameplay::PlayingUpdate g_update;
chusan::gameplay::TrackModes g_modes;
ar::sites::EndedSite g_ended;
ar::sites::TickSite g_tick;
std::uint32_t g_flag_off = 0;
DataFn g_play_data = nullptr;
BoolFn g_is_versus = nullptr;
BoolFn g_is_timed = nullptr;  // null on builds without that mode
BoolFn g_all_judged = nullptr;

// state
bool g_restarting = false;  // our transition to the start state is on its way
bool g_fast_next = false;   // the intro state that follows it becomes the fast one
int g_done = 0;             // restarts of the current track

void Log(const char* fmt, int a = 0, int b = 0) {
    char msg[200];
    std::snprintf(msg, sizeof(msg), fmt, a, b);
    g_api->log(kModName, msg);
}

bool Read(std::uintptr_t va, void* out, std::size_t n) {
    return g_api->read_memory(reinterpret_cast<const void*>(va), out, static_cast<std::uint32_t>(n));
}

bool Write(std::uintptr_t va, const void* in, std::size_t n) {
    return g_api->write_memory(reinterpret_cast<void*>(va), static_cast<const std::uint8_t*>(in),
                               static_cast<std::uint32_t>(n));
}

std::uint32_t Get32(std::uintptr_t va) {
    std::uint32_t v = 0;
    Read(va, &v, 4);
    return v;
}

std::uint8_t Get8(std::uintptr_t va) {
    std::uint8_t v = 0;
    Read(va, &v, 1);
    return v;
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
    std::uint8_t op = 0;
    std::int32_t rel = 0;
    if (!Read(call, &op, 1) || op != 0xE8 || !Read(call + 1, &rel, 4)) return 0;
    return FollowJumps(call + 5 + static_cast<std::uintptr_t>(rel));
}

// Playing state, right before the game tests whether the track has ended
// (esi = PlayMusic). When a skill or the track skip has just ended it, the
// flag is cleared - the game's test then says "still playing", so nothing of
// the end sequence starts - and the start state is requested: the state
// machine leaves the playing state and re-enters the track by itself.
void OnPlayingUpdate(RegisterContext& ctx, void*) {
    const std::uintptr_t self = ctx.esi;
    const std::uint32_t holder = Get32(g_update.holder);
    if (!self || !holder || g_restarting) return;
    const std::uintptr_t data = g_play_data(reinterpret_cast<void*>(holder));
    if (!data) return;

    const std::uintptr_t flag = data + g_ended.skip_off + g_flag_off;
    if (Get8(flag) != 1) return;

    const bool life_mode = (Get8(data + g_ended.mode_off[0]) | Get8(data + g_ended.mode_off[1]) |
                            Get8(data + g_ended.mode_off[2])) != 0;
    const bool all_judged = g_all_judged(reinterpret_cast<void*>(data + g_ended.judged_off));
    const bool versus = g_is_versus(reinterpret_cast<void*>(holder)) ||
                        (g_is_timed && g_is_timed(reinterpret_cast<void*>(holder)));
    const bool synced = Get8(self + g_modes.sync) != 0;
    if (ar::sites::Decide(true, all_judged, life_mode, versus, synced, g_done, g_limit) != ar::sites::Action::Restart) {
        if (g_trace) Log("track ended by a skill / track skip: left to the game (restarts done %d, limit %d)", g_done, g_limit);
        return;
    }

    const std::uint16_t clear = 0;          // the flag and its companion byte
    const std::uint32_t next = kStartState;
    if (!Write(flag, &clear, sizeof(clear)) || !Write(self + g_tick.next_off, &next, sizeof(next))) return;
    g_restarting = true;
    ++g_done;
    Log("track ended by a skill / track skip: restarting it (restart %d)", g_done);
}

// Entry of the "enter the state" dispatcher (ecx = PlayMusic), before it
// reads the state.
void OnEnterState(RegisterContext& ctx, void*) {
    const std::uintptr_t self = ctx.ecx;
    if (!self) return;
    const std::uint32_t state = Get32(self + g_tick.state_off);
    if (state == kStartState) {
        if (g_restarting) {
            g_restarting = false;
            g_fast_next = g_fast;
        } else {
            g_done = 0;  // a track started by the game, or by another mod's retry
            g_fast_next = false;
        }
        return;
    }
    if (g_fast_next && state == kIntroState) {
        const std::uint32_t fast = kFastState;
        if (Write(self + g_tick.state_off, &fast, sizeof(fast)) && g_trace) Log("intro waits skipped (state %d)", kFastState);
    }
    g_fast_next = false;
    g_restarting = false;
}

bool Install() {
    using namespace ar::sites;
    const std::uintptr_t base = g_api->get_module_base();

    std::uint8_t ended[kEndedReadLength] = {}, getter[kFlagLength] = {};
    if (!chusan::gameplay::find_playing_update(g_api, kModName, g_update) ||
        !chusan::gameplay::find_track_modes(g_api, g_modes)) {
        Log("playing state update not found on this build");
        return false;
    }
    const std::uintptr_t ended_fn = g_update.ended_fn;
    if (!ended_fn || !Read(ended_fn, ended, sizeof(ended)) || !ParseEndedSite(ended, sizeof(ended), g_ended)) {
        Log("end-of-track test has an unexpected shape");
        return false;
    }
    const std::uintptr_t flag_fn = CallTarget(ended_fn + g_ended.flag_call);
    const std::uintptr_t judged_fn = CallTarget(ended_fn + kEndedJudgedCall);
    if (!flag_fn || !judged_fn || !Read(flag_fn, getter, sizeof(getter)) ||
        !ParseFlagGetter(getter, sizeof(getter), g_flag_off)) {
        Log("end-of-track helpers have an unexpected shape");
        return false;
    }

    // the state machine's fields and its "enter the state" slot, from the slot that applies a transition
    const std::uintptr_t vtable = g_api->resolve_class_vtable(kPlayMusicClass);
    std::uintptr_t init_fn = 0;
    for (std::uint32_t slot = 0; vtable && slot < 16 && !init_fn; ++slot) {
        const std::uint32_t entry = Get32(vtable + slot * 4);
        if (entry < base) break;
        std::uint8_t tick[kTickLength] = {};
        if (!Read(FollowJumps(entry), tick, sizeof(tick)) || !ParseTickSite(tick, sizeof(tick), g_tick)) continue;
        init_fn = FollowJumps(Get32(vtable + g_tick.init_slot * 4));
    }
    std::uint8_t init[kInitLength] = {};
    if (!init_fn || !Read(init_fn, init, sizeof(init)) || !Match(init, sizeof(init), kInitPattern)) {
        Log("PlayMusic state machine not recognised");
        return false;
    }

    g_play_data = reinterpret_cast<DataFn>(g_update.data_fn);
    g_is_versus = reinterpret_cast<BoolFn>(g_update.versus_fn);
    g_is_timed = reinterpret_cast<BoolFn>(g_update.timed_fn);
    g_all_judged = reinterpret_cast<BoolFn>(judged_fn);

    if (!g_api->install_mid_hook(kModName, init_fn - base, &OnEnterState, nullptr) ||
        !g_api->install_mid_hook(kModName, g_update.hook - base, &OnPlayingUpdate, nullptr)) {
        Log("hooks could not be installed");
        return false;
    }
    return true;
}

}  // namespace

extern "C" __declspec(dllexport) void ModOnLoad(const ModAPI* api) {
    g_api = api;
    api->log(kModName, "loaded");
    const bool enabled = api->get_config_int(kModName, "enabled", 1) != 0;
    g_fast = api->get_config_int(kModName, "fast", 1) != 0;
    g_limit = api->get_config_int(kModName, "max_restarts", 0);
    g_trace = api->get_config_int(kModName, "trace", 0) != 0;
    if (!enabled) {
        api->log(kModName, "off in the config");
        return;
    }
    api->log(kModName, Install() ? "on: a track ended by a skill / track skip restarts by itself"
                                 : "left as is on this build - see above");
}
