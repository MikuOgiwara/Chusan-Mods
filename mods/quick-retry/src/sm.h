// Runtime-anchored access to the game's gameplay state machines.
//
// Anchoring recipe, entirely version-agnostic (no offset is ever hardcoded):
//
//   resolve_class_vtable("projGame::Play")  -> vtable address
//   vtable[init_slot]                       -> the initFunc dispatcher
//   that address - get_module_base()        -> RVA for install_mid_hook
//
// The dispatcher is __thiscall, so at its first instruction ecx is the state
// machine instance. Capturing it is the whole point of the hook: it is the
// handle we need to drive a transition later.
//
// The state id lives at instance + Config::state_offset (0x10), per
// research/investigations/2026-07-11-screen-tracking-investigation.md.

#pragma once

#include <cstdint>

struct ModAPI;

namespace qr::sm {

struct Machine {
    const char* class_name;
    std::uintptr_t vtable;      // 0 when the class is absent on this build
    std::uintptr_t slot[8];     // absolute addresses of the resolved slots
    unsigned slot_count;

    void* volatile instance;    // captured from ecx; written on the game thread
    volatile int last_state;    // -1 until the dispatcher first fires
    volatile int prev_state;    // the state before last_state, -1 until known
    volatile long fires;
};

// Resolves both machines and installs the hooks. Returns false when nothing
// could be anchored at all - the mod then stays inert instead of guessing.
bool init(const ModAPI* api);

Machine& play();   // projGame::Play        - 16 states, 11 = PlayMusic
Machine& music();  // projGame::PlayMusic   - the per-track sub-machine

// Reads the state id through ModAPI::read_memory, so a stale or bogus
// instance returns false instead of faulting.
bool read_state(void* instance, int* out_state);
bool write_state(void* instance, int state);

const char* play_state_name(int state);

} // namespace qr::sm
