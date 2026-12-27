#include "sm.h"

#include <chusan/modapi.h>

#include <windows.h>

#include "card_reader.h"
#include "config.h"
#include "log.h"
#include "retry.h"

namespace qr::sm {

namespace {

const ModAPI* g_api = nullptr;

Machine g_play{"projGame::Play", 0, {}, 0, nullptr, -1, -1, 0};
Machine g_music{"projGame::PlayMusic", 0, {}, 0, nullptr, -1, -1, 0};

// Slots shared by every earth::StateMachine<T> instantiation (the base's own
// stubs, folded by the linker). Hooking one of those would fire for every
// state machine in the game, so they are skipped - discovered at runtime from
// earth::StateMachineBase's vtable rather than hardcoded.
std::uintptr_t g_shared[8];
unsigned g_shared_count = 0;

struct HookTag {
    Machine* machine;
    unsigned slot;
    volatile long fires;
    volatile unsigned long thread_id;
};

HookTag g_tags[16];
unsigned g_tag_count = 0;

// projGame::Play registers its states by explicit index in its constructor.
// Names from research/investigations/2026-07-11-screen-tracking-investigation.md.
const char* kPlayStateNames[17] = {
    "PlayModeSelect", "PlayContinueBonus", "PlayTutorial", "PlayCourseSelect",
    "PlayMapSelect", "PlayTicket", "PlaySelect", "PlayCourseReady",
    "PlayLinkedVerseSelect", "PlayLinkedVerse", "PlayNetBattle", "PlayMusic",
    "PlayMusicResult", "PlayTotalResult", "PlayUserBox", "PlayMateGarden", "PlayGameOver",
};

bool read_ptr(std::uintptr_t address, std::uintptr_t* out) {
    return g_api->read_memory(reinterpret_cast<const void*>(address), out, sizeof(*out));
}

bool is_shared(std::uintptr_t address) {
    for (unsigned i = 0; i < g_shared_count; ++i) {
        if (g_shared[i] == address) return true;
    }
    return false;
}

bool already_hooked(std::uintptr_t address) {
    for (unsigned i = 0; i < g_tag_count; ++i) {
        Machine* m = g_tags[i].machine;
        if (m->slot[g_tags[i].slot] == address) return true;
    }
    return false;
}

// A mid-hook overwrites the entry point with a 5-byte jmp, rounded up to the
// next whole instruction. On every earth::StateMachine<T> the init and term
// slots sit exactly 5 bytes apart, so hooking both risks the first hook
// clobbering the second's first instruction. Refuse anything that close.
constexpr std::uintptr_t kMinHookDistance = 16;

bool too_close_to_existing_hook(std::uintptr_t address, std::uintptr_t* conflict) {
    for (unsigned i = 0; i < g_tag_count; ++i) {
        const std::uintptr_t other = g_tags[i].machine->slot[g_tags[i].slot];
        const std::uintptr_t gap = address > other ? address - other : other - address;
        if (gap < kMinHookDistance) {
            *conflict = other;
            return true;
        }
    }
    return false;
}

void OnSlotHit(RegisterContext& ctx, void* user_data) {
    HookTag* tag = static_cast<HookTag*>(user_data);
    Machine* m = tag->machine;
    void* self = reinterpret_cast<void*>(ctx.ecx);

    const long fires = InterlockedIncrement(&tag->fires);

    // First hit of each slot is the interesting one: it tells us which thread
    // this slot runs on, which answers whether a retry can be driven from here.
    if (fires == 1) {
        tag->thread_id = GetCurrentThreadId();
        int state = -1;
        read_state(self, &state);
        logf("slot %u of %s first hit: thread=%lu this=0x%08X state=%d",
             tag->slot, m->class_name, tag->thread_id,
             reinterpret_cast<unsigned>(self), state);
    } else if ((fires % 1800) == 0) {
        // A slot ticking every frame will reach this regularly; one that only
        // fires on transitions never will. That distinction is what tells us
        // where the retry can safely run.
        logf("slot %u of %s: %ld hits so far (thread=%lu)",
             tag->slot, m->class_name, fires, tag->thread_id);
    }

    if (tag->slot == static_cast<unsigned>(config().init_slot)) {
        m->instance = self;
        InterlockedIncrement(&m->fires);
        if (m == &g_music) retry::on_music_init(self);

        int state = -1;
        if (read_state(self, &state) && state != m->last_state) {
            if (m == &g_play) {
                logf("%s state %d -> %d (%s)", m->class_name, m->last_state, state,
                     play_state_name(state));
            } else {
                logf("%s state %d -> %d", m->class_name, m->last_state, state);
            }
            m->prev_state = m->last_state;
            m->last_state = state;
        }
    }

    // We are on a game thread inside a real call frame of the state machine:
    // the safest possible place to run a pending retry.
    if (m == &g_play && tag->slot == static_cast<unsigned>(config().tick_slot)) {
        card_reader::on_game_tick();
    }
    retry::run_pending(m->class_name, tag->slot);
}

bool hook_slot(Machine* m, unsigned slot) {
    if (slot >= m->slot_count) return false;

    const std::uintptr_t address = m->slot[slot];
    if (address == 0) return false;

    if (is_shared(address)) {
        logf("skipping slot %u of %s: shared with earth::StateMachineBase",
             slot, m->class_name);
        return false;
    }
    if (already_hooked(address)) return false;

    std::uintptr_t conflict = 0;
    if (too_close_to_existing_hook(address, &conflict)) {
        logf("skipping slot %u of %s at 0x%08X: within %u bytes of the hook at "
             "0x%08X, they would overwrite each other",
             slot, m->class_name, static_cast<unsigned>(address),
             static_cast<unsigned>(kMinHookDistance), static_cast<unsigned>(conflict));
        return false;
    }

    if (g_tag_count >= (sizeof(g_tags) / sizeof(g_tags[0]))) return false;

    const std::uintptr_t base = g_api->get_module_base();
    if (address <= base) {
        logf("slot %u of %s: address 0x%08X below module base, skipped",
             slot, m->class_name, static_cast<unsigned>(address));
        return false;
    }

    HookTag* tag = &g_tags[g_tag_count];
    tag->machine = m;
    tag->slot = slot;
    tag->fires = 0;
    tag->thread_id = 0;

    const std::uintptr_t rva = address - base;
    if (!g_api->install_mid_hook(kModName, rva, &OnSlotHit, tag)) {
        logf("install_mid_hook failed for slot %u of %s (rva 0x%08X)",
             slot, m->class_name, static_cast<unsigned>(rva));
        return false;
    }

    ++g_tag_count;
    logf("hooked slot %u of %s at rva 0x%08X", slot, m->class_name,
         static_cast<unsigned>(rva));
    return true;
}

bool resolve(Machine* m) {
    m->vtable = g_api->resolve_class_vtable(m->class_name);
    if (m->vtable == 0) {
        logf("resolve_class_vtable(\"%s\") returned 0 - absent on this build",
             m->class_name);
        return false;
    }

    m->slot_count = 0;
    for (unsigned i = 0; i < 8; ++i) {
        std::uintptr_t address = 0;
        if (!read_ptr(m->vtable + i * sizeof(std::uintptr_t), &address) || address == 0) break;
        m->slot[i] = address;
        m->slot_count = i + 1;
    }

    const std::uintptr_t base = g_api->get_module_base();
    logf("%s: vtable=0x%08X slots=%u init_slot[%d]=+0x%08X term_slot[%d]=+0x%08X",
         m->class_name, static_cast<unsigned>(m->vtable), m->slot_count,
         config().init_slot,
         m->slot_count > static_cast<unsigned>(config().init_slot)
             ? static_cast<unsigned>(m->slot[config().init_slot] - base) : 0u,
         config().term_slot,
         m->slot_count > static_cast<unsigned>(config().term_slot)
             ? static_cast<unsigned>(m->slot[config().term_slot] - base) : 0u);

    return m->slot_count > 0;
}

void load_shared_slots() {
    const std::uintptr_t base_vt = g_api->resolve_class_vtable("earth::StateMachineBase");
    if (base_vt == 0) {
        logf("earth::StateMachineBase not resolvable - no shared-slot filter");
        return;
    }
    for (unsigned i = 0; i < 8; ++i) {
        std::uintptr_t address = 0;
        if (!read_ptr(base_vt + i * sizeof(std::uintptr_t), &address) || address == 0) break;
        g_shared[g_shared_count++] = address;
    }
    logf("earth::StateMachineBase: %u shared slots will be skipped", g_shared_count);
}

} // namespace

bool init(const ModAPI* api) {
    g_api = api;

    load_shared_slots();

    const bool have_play = resolve(&g_play);
    const bool have_music = resolve(&g_music);
    if (!have_play && !have_music) return false;

    const Config& c = config();
    const unsigned init_slot = static_cast<unsigned>(c.init_slot);

    if (have_play) {
        if (c.explore) {
            // Slot 0 is the destructor and slot 1 is the base's shared stub;
            // everything else is fair game and tells us who ticks per frame.
            for (unsigned slot = 2; slot < g_play.slot_count; ++slot) hook_slot(&g_play, slot);
        } else {
            // init_slot captures the instance and the state; tick_slot is the
            // per-frame game-thread site the retry is executed from.
            hook_slot(&g_play, init_slot);
            hook_slot(&g_play, static_cast<unsigned>(c.tick_slot));
        }
    }

    if (have_music) {
        hook_slot(&g_music, init_slot);
        if (c.explore) hook_slot(&g_music, static_cast<unsigned>(c.term_slot));
    }

    logf("%u hook(s) installed", g_tag_count);
    return g_tag_count > 0;
}

Machine& play() { return g_play; }
Machine& music() { return g_music; }

bool read_state(void* instance, int* out_state) {
    if (!instance || !g_api) return false;
    const void* address =
        reinterpret_cast<const std::uint8_t*>(instance) + config().state_offset;
    return g_api->read_memory(address, out_state, sizeof(*out_state));
}

bool write_state(void* instance, int state) {
    if (!instance || !g_api) return false;
    void* address = reinterpret_cast<std::uint8_t*>(instance) + config().state_offset;
    return g_api->write_memory(address, reinterpret_cast<const std::uint8_t*>(&state),
                               sizeof(state));
}

const char* play_state_name(int state) {
    if (state < 0 || state >= 17) return "out-of-range";
    return kPlayStateNames[state];
}

} // namespace qr::sm
