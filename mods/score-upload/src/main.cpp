// score_upload - asks the game to upload play results after EVERY track,
// instead of only once at credit end.
//
// How: the game's own credit-end upload function (UpsertUserAll submitter)
// is found by byte signature (upload_signature.h, no hardcoded offset).
// A mid-hook at its entry captures the `this` object and both arguments
// the game itself uses. The trigger is the per-track result screen's own
// state machine (projView::PlayMusicResultScoreObject::Impl), resolved via
// RTTI at runtime - any of its virtual slots firing means a result screen
// is active; the upload is re-requested there (main thread, track data
// committed), rate-limited so a screen's worth of slot calls uploads once.
//
// Why not on_track_ended / on_screen_entered: on MATE 2.50 the former is
// sourced from the playlog serializer, which runs per track AT CREDIT END
// from inside the game's own upload call (calling the upload there is
// reentrant and corrupts the in-flight request - v1 broke the credit-end
// save exactly this way), and the latter simply does not fire on 2.50
// (no screen address table for this build).
//
// Graceful degradation: the context only exists after the game's first
// credit-end upload, so the first credit of a session saves the vanilla
// way. If the signature or the class doesn't match the running build the
// mod stays inactive; a crash inside the call disables it for the session.

#include <chusan/modapi.h>

#include <cstdint>
#include <cstdio>
#include <cstring>

#include <windows.h>

#include "upload_signature.h"

static const char* kModName = "score_upload";
static const ModAPI* g_api = nullptr;

static char g_mod_dir[MAX_PATH] = {};

BOOL WINAPI DllMain(HINSTANCE hinst, DWORD reason, void*) {
    if (reason == DLL_PROCESS_ATTACH) {
        GetModuleFileNameA(hinst, g_mod_dir, MAX_PATH);
        char* slash = std::strrchr(g_mod_dir, '\\');
        if (slash) *(slash + 1) = '\0';
    }
    return TRUE;
}

static std::uintptr_t g_base = 0;
static std::uintptr_t g_upload_rva = 0;
static bool g_enabled = true;

static volatile std::uint32_t g_ctx_this = 0;
static volatile std::uint32_t g_ctx_arg1 = 0;
static volatile std::uint32_t g_ctx_arg2 = 0;
static volatile bool g_have_ctx = false;

// Observe-only mode: hooks stay installed (context capture + caller
// identification) but the mod never triggers uploads itself. This is the
// default until the staging step is understood - triggering uploads broke
// the game's own credit-end save (see research notes 2026-09-22).
static bool g_trigger_uploads = false;
// Writes every UpsertUserAll body to mods\\score_upload_request_dump_NNN.json.
// Off by default: the body contains userId and segaIdAuthKey.
static bool g_request_dump = false;

static const std::uint32_t kResultSlotFirst = 2; // slots 0/1 = destructors
static const std::uint32_t kResultSlotCount = 8;
static std::uint32_t g_slot_hits[kResultSlotCount] = {};
static std::uint32_t g_last_upload_tick = 0;
static const std::uint32_t kUploadCooldownMs = 8000;

using UploadFn = void (__thiscall*)(void* self, std::uint32_t arg1, std::uint32_t arg2);

// section_copy snapshots one named section of the user-data singleton
// (settings sync - observed firing at track start, kept as a quiet probe).
static const char kSectionCopySignature[] =
    "55 8D 6C 24 A0 83 EC 60 6A FF 68 ?? ?? ?? ?? 64"
    "A1 00 00 00 00 50 81 EC 98 00 00 00 A1 ?? ?? ??"
    "?? 33 C5 89 45 5C 53 56 57 50 8D 45 F4 64 A3 00"
    "00 00 00 8B D9 8B 7D 68 8D 4D 00 33 F6 89 75 0C";

static const char kUserClientCtrlCtorSignature[] =
    "55 8B EC 6A FF 68 ?? ?? ?? ?? 64 A1 00 00 00 00"
    "50 51 53 56 57 A1 ?? ?? ?? ?? 33 C5 50 8D 45 F4"
    "64 A3 00 00 00 00 8B F1 89 75 F0 6A 00 C7 06 ??"
    "?? ?? ??";

// UserClientCtrl instance, captured at construction (boot, before any
// credit). The upload's userData argument lives inside it at a
// build-specific offset that ResolveLayout reads out of the code.
//
// The construction site itself is still found by AOB
// (kUserClientCtrlCtorSignature) - there's no cheaper way to catch a
// specific *call*, RTTI only resolves types/vtables, not call sites. But the
// class is RTTI-named (projView::UserClientCtrl, confirmed live via Ghidra
// 2026-09-28), so the capture is self-verifying: the object's own vtable
// pointer (first 4 bytes) is checked against resolve_class_vtable() before
// it's trusted, so a future build where the AOB coincidentally matches
// unrelated code is caught and logged instead of silently corrupting g_uc.
static std::uintptr_t g_uc_vtable = 0;
static volatile std::uint32_t g_uc = 0;
static std::uint32_t g_last_watch_tick = 0;

static bool ReadU32(std::uintptr_t addr, std::uint32_t* out) {
    return g_api->read_memory(reinterpret_cast<const void*>(addr), out, 4);
}

// The mid-hook fires at the ctor's very entry (the AOB anchors the SEH
// prologue), BEFORE the constructor body writes `*this = vftable` - so the
// vtable field is still whatever the fresh allocation happened to hold
// (usually zero). Verifying here would reject every real construction.
// Capture unconditionally; VerifyUcVtable (called later, once construction
// has had time to finish) does the actual self-check.
static void OnUserClientCtrlCtor(RegisterContext& ctx, void*) {
    g_uc = ctx.ecx;
    char msg[96];
    std::snprintf(msg, sizeof(msg), "UserClientCtrl constructed: this=0x%08X", ctx.ecx);
    g_api->log(kModName, msg);
}

static bool g_uc_verified = false;

static void VerifyUcVtable() {
    if (g_uc_verified || g_uc == 0 || g_uc_vtable == 0) return;
    g_uc_verified = true;
    std::uint32_t vtable = 0;
    if (!ReadU32(g_uc, &vtable) || vtable != g_uc_vtable) {
        char msg[128];
        std::snprintf(msg, sizeof(msg),
            "vtable mismatch on captured object (this=0x%08X vtable=0x%08X,"
            " expected 0x%08IX) - not projView::UserClientCtrl, clearing capture",
            g_uc, vtable, g_uc_vtable);
        g_api->log(kModName, msg);
        g_uc = 0;
    }
}


// Every address and layout offset below is read out of the running build's
// own code at load time - nothing hardcoded. Verified 2026-09-28 on both
// known builds, and the values really do differ between them:
//   save-client global      2.50 0x01CB554C   2.47 0x01C74D44
//   UC -> userData (arg1)   2.50 +0x838       2.47 +0x728
//   userData -> source list 2.50 +0x4F4       2.47 +0x434
// Chain (Ghidra 2.50 names): UserClientCtrl handler FUN_00ba3890 does
//   push UC+arg2_off; push UC+userdata_off; call FUN_00963ee0
// FUN_00963ee0: mov ecx,[save_global]; call FUN_00993a80 (the "step" that
// gates on [save+0x10]==0, dispatches through [save+0xC]'s vtable, and marks
// [save+0x10]=0x96 = UpsertUserAll in flight); the vtable slot lands on
// FUN_00999480 (mov ecx,[ecx+4]; jmp -> upload submitter).
struct DerivedLayout {
    std::uintptr_t save_global = 0;
    std::uint32_t userdata_off = 0;
    std::uint32_t arg2_off = 0;
    std::uint32_t list_off = 0;
    std::uint32_t slot_off = 0;
    std::uint32_t live_off = 0; // UC -> live userData the snapshot is rebuilt from
    std::uintptr_t convert_fn = 0; // __thiscall(live, out): builds an upload userData
    std::uintptr_t dtor_fn = 0;    // __thiscall(userData): destroys it
    std::uintptr_t step_fn = 0;    // __thiscall(save, a1, a2): gated dispatch, marks 0x96
    std::uintptr_t poll_fn = 0;    // __thiscall(save, out): consumes 0x97/0xC8, resets to 0
    bool ok = false;
};
static DerivedLayout g_lay;

static std::uintptr_t FollowJumps(std::uintptr_t va) {
    for (int i = 0; i < 8; ++i) {
        std::uint8_t op = 0;
        std::int32_t rel = 0;
        if (!g_api->read_memory(reinterpret_cast<const void*>(va), &op, 1) || op != 0xE9 ||
            !g_api->read_memory(reinterpret_cast<const void*>(va + 1), &rel, 4)) {
            return va;
        }
        va = va + 5 + static_cast<std::uintptr_t>(rel);
    }
    return va;
}

// Like FollowJumps but stops on `target` - needed when the target itself is
// hooked (a mid-hook patches its entry with a jmp that must not be followed).
static bool JumpsReach(std::uintptr_t va, std::uintptr_t target) {
    for (int i = 0; i < 8; ++i) {
        if (va == target) return true;
        std::uint8_t op = 0;
        std::int32_t rel = 0;
        if (!g_api->read_memory(reinterpret_cast<const void*>(va), &op, 1) || op != 0xE9 ||
            !g_api->read_memory(reinterpret_cast<const void*>(va + 1), &rel, 4)) {
            return false;
        }
        va = va + 5 + static_cast<std::uintptr_t>(rel);
    }
    return va == target;
}

static std::uintptr_t CallTarget(std::uintptr_t call_va) {
    std::int32_t rel = 0;
    if (!g_api->read_memory(reinterpret_cast<const void*>(call_va + 1), &rel, 4)) return 0;
    return FollowJumps(call_va + 5 + static_cast<std::uintptr_t>(rel));
}

template <typename Fn>
static void ForEachMatch(const char* pattern, Fn fn) {
    std::uintptr_t from = 0;
    for (int guard = 0; guard < 256; ++guard) {
        std::uintptr_t rva = g_api->scan_pattern(kModName, pattern, from);
        if (rva == 0) return;
        fn(g_base + rva);
        from = rva + 1;
    }
}

static bool FindBytes(const std::uint8_t* hay, std::uint32_t n, const std::uint8_t* needle,
                      std::uint32_t m) {
    for (std::uint32_t i = 0; i + m <= n; ++i) {
        if (std::memcmp(hay + i, needle, m) == 0) return true;
    }
    return false;
}

static void ResolveLayout() {
    // 1. The UpsertUserAll step runner: one of several same-shaped
    //    per-request runners, the only one that writes state 0x96.
    static const std::uint8_t kState96[] = {0xC7, 0x46, 0x10, 0x96, 0x00, 0x00, 0x00};
    std::uintptr_t step = 0;
    int step_count = 0;
    ForEachMatch("56 8B F1 83 7E 10 00 74 06 32 C0 5E C2 08 00 8B 4E 0C", [&](std::uintptr_t va) {
        std::uint8_t body[0x60];
        if (!g_api->read_memory(reinterpret_cast<const void*>(va), body, sizeof(body)) ||
            !FindBytes(body, sizeof(body), kState96, sizeof(kState96))) {
            return;
        }
        ++step_count;
        step = va;
        for (std::uint32_t i = 0x12; i + 7 < sizeof(body); ++i) {
            if (body[i] == 0x8B && body[i + 1] == 0x40 && body[i + 3] == 0xFF && body[i + 4] == 0xD0) {
                g_lay.slot_off = body[i + 2];
                break;
            }
            if (body[i] == 0x8B && body[i + 1] == 0x80 && body[i + 6] == 0xFF && body[i + 7] == 0xD0) {
                std::memcpy(&g_lay.slot_off, body + i + 2, 4);
                break;
            }
        }
    });
    g_lay.step_fn = step;
    // The matching response poll: 0xC8 (failed) or 0x97 (done) -> reset to 0.
    int poll_count = 0;
    ForEachMatch("8B D1 8B 42 10 3D C8 00 00 00 75 08 33 C0 89 42 10 C2 04 00 3D 97 00 00 00",
        [&](std::uintptr_t va) {
            ++poll_count;
            g_lay.poll_fn = va;
        });
    if (poll_count != 1) g_lay.poll_fn = 0;
    if (step_count != 1 || g_lay.slot_off == 0) {
        char msg[128];
        std::snprintf(msg, sizeof(msg), "layout: step runner not resolved (%d candidates, slot 0x%X)",
            step_count, g_lay.slot_off);
        g_api->log(kModName, msg);
        return;
    }

    // 2. The wrapper that loads the save-client singleton into ecx and calls
    //    that step runner - its mov ecx,[imm32] operand is the global.
    std::uintptr_t wrapper = 0;
    int wrapper_count = 0;
    ForEachMatch("FF 74 24 08 8B 0D ?? ?? ?? ?? FF 74 24 08 E8 ?? ?? ?? ?? C3", [&](std::uintptr_t va) {
        if (CallTarget(va + 14) != step) return;
        std::uint32_t global = 0;
        if (!g_api->read_memory(reinterpret_cast<const void*>(va + 6), &global, 4)) return;
        ++wrapper_count;
        wrapper = va;
        g_lay.save_global = global;
    });
    if (wrapper_count != 1) {
        char msg[96];
        std::snprintf(msg, sizeof(msg), "layout: save-client wrapper not resolved (%d)", wrapper_count);
        g_api->log(kModName, msg);
        return;
    }

    // 3. The UserClientCtrl handler's call into that wrapper - its two
    //    lea eax,[esi+X]; push eax give the UC-relative argument offsets.
    int site_count = 0;
    ForEachMatch("8D 46 ?? 50 8D 86 ?? ?? ?? ?? 50 E8", [&](std::uintptr_t va) {
        if (CallTarget(va + 11) != wrapper) return;
        std::uint8_t a2 = 0;
        std::uint32_t a1 = 0;
        if (!g_api->read_memory(reinterpret_cast<const void*>(va + 2), &a2, 1) ||
            !g_api->read_memory(reinterpret_cast<const void*>(va + 6), &a1, 4)) {
            return;
        }
        ++site_count;
        g_lay.arg2_off = a2;
        g_lay.userdata_off = a1;
    });
    if (site_count != 1) {
        char msg[96];
        std::snprintf(msg, sizeof(msg), "layout: trigger call site not resolved (%d)", site_count);
        g_api->log(kModName, msg);
        return;
    }

    // 4. The request builder's read of the per-credit playlog source list
    //    (mov ebx,[esi+disp32]) - disp32 is the list's offset in userData.
    int list_count = 0;
    ForEachMatch("89 B5 ?? ?? ?? ?? E8 ?? ?? ?? ?? E8 ?? ?? ?? ?? 8B 9E ?? ?? ?? ?? 89 85",
        [&](std::uintptr_t va) {
            std::uint32_t off = 0;
            if (!g_api->read_memory(reinterpret_cast<const void*>(va + 18), &off, 4)) return;
            ++list_count;
            g_lay.list_off = off;
        });
    if (list_count != 1) {
        char msg[96];
        std::snprintf(msg, sizeof(msg), "layout: playlog list offset not resolved (%d)", list_count);
        g_api->log(kModName, msg);
        return;
    }

    g_lay.ok = true;

    // 5. The live userData the snapshot gets rebuilt from at credit end.
    //    The snapshot builder move-assigns into UC+userdata_off via
    //    `lea ecx,[esi+userdata_off]; mov [ebp-4],0; call`; its caller passes
    //    `lea eax,[edi+X]; push eax; lea ecx,[edi+Y]` -> live = UC + (X - Y).
    //    (2.50: UC+0x26F0, 2.47: UC+0x24A8.) Diagnostic-only for now.
    char pat[96];
    std::snprintf(pat, sizeof(pat), "8D 8E %02X %02X %02X %02X C7 45 FC 00 00 00 00 E8",
        g_lay.userdata_off & 0xFF, (g_lay.userdata_off >> 8) & 0xFF,
        (g_lay.userdata_off >> 16) & 0xFF, (g_lay.userdata_off >> 24) & 0xFF);
    std::uintptr_t builder = 0;
    int builder_count = 0;
    ForEachMatch(pat, [&](std::uintptr_t va) {
        std::uint8_t back[0x400];
        if (!g_api->read_memory(reinterpret_cast<const void*>(va - sizeof(back)), back, sizeof(back))) return;
        static const std::uint8_t kProlog[] = {0x55, 0x8B, 0xEC, 0x6A, 0xFF, 0x68};
        for (int i = static_cast<int>(sizeof(back)) - static_cast<int>(sizeof(kProlog)); i >= 0; --i) {
            if (std::memcmp(back + i, kProlog, sizeof(kProlog)) == 0) {
                builder = va - sizeof(back) + i;
                ++builder_count;
                return;
            }
        }
    });
    int live_count = 0;
    if (builder_count == 1) {
        ForEachMatch("8D 87 ?? ?? ?? ?? 50 8D 4F ?? E8", [&](std::uintptr_t va) {
            if (CallTarget(va + 10) != builder) return;
            std::uint32_t x = 0;
            std::uint8_t y = 0;
            if (!g_api->read_memory(reinterpret_cast<const void*>(va + 2), &x, 4) ||
                !g_api->read_memory(reinterpret_cast<const void*>(va + 9), &y, 1) || x <= y) {
                return;
            }
            ++live_count;
            g_lay.live_off = x - y;
        });
    }
    // 6. Inside that same builder: the converter it calls on the live
    //    userData (`lea eax,[ebp-X]; mov ecx,ebx; push eax; call`) and the
    //    destructor it runs on the temporary afterwards
    //    (`lea ecx,[ebp-X]; mov [ebp-4],-1; call`).
    if (builder_count == 1) {
        std::uint8_t body[0x200];
        if (g_api->read_memory(reinterpret_cast<const void*>(builder), body, sizeof(body))) {
            for (std::uint32_t i = 0; i + 18 < sizeof(body); ++i) {
                if (!g_lay.convert_fn && body[i] == 0x8D && body[i + 1] == 0x85 &&
                    body[i + 6] == 0x8B && body[i + 7] == 0xCB && body[i + 8] == 0x50 && body[i + 9] == 0xE8) {
                    g_lay.convert_fn = CallTarget(builder + i + 9);
                }
                if (!g_lay.dtor_fn && body[i] == 0x8D && body[i + 1] == 0x8D && body[i + 6] == 0xC7 &&
                    body[i + 7] == 0x45 && body[i + 8] == 0xFC && body[i + 9] == 0xFF &&
                    body[i + 12] == 0xFF && body[i + 13] == 0xE8) {
                    g_lay.dtor_fn = CallTarget(builder + i + 13);
                }
            }
        }
    }
    if (live_count != 1) {
        g_lay.live_off = 0;
        char lmsg[128];
        std::snprintf(lmsg, sizeof(lmsg), "layout: live userData offset not resolved (builder %d, callers %d)",
            builder_count, live_count);
        g_api->log(kModName, lmsg);
    }

    char msg[256];
    std::snprintf(msg, sizeof(msg),
        "layout resolved: save_global=0x%08IX userData=UC+0x%X arg2=UC+0x%X "
        "list=userData+0x%X dispatch slot=+0x%X liveUserData=UC+0x%X convert=%s dtor=%s poll=%s",
        g_lay.save_global, g_lay.userdata_off, g_lay.arg2_off, g_lay.list_off, g_lay.slot_off,
        g_lay.live_off, g_lay.convert_fn ? "ok" : "MISSING", g_lay.dtor_fn ? "ok" : "MISSING",
        g_lay.poll_fn ? "ok" : "MISSING");
    g_api->log(kModName, msg);
}

// Rebuilds the exact (this, arg1, arg2) the game itself passes to the upload
// submitter - available from boot, no credit-end capture needed. Self-checks
// that the dispatch slot really forwards to the upload function before
// trusting the pointer it reads.
static bool ResolveUploadContext(std::uint32_t* out_this, std::uint32_t* out_a1,
                                 std::uint32_t* out_a2, const char** why) {
    if (!g_lay.ok) { *why = "layout not resolved on this build"; return false; }
    if (g_uc == 0) { *why = "UserClientCtrl not captured yet"; return false; }
    std::uint32_t save = 0, busy = 0, obj = 0, vtable = 0, slot_fn = 0, self = 0;
    if (!ReadU32(g_lay.save_global, &save) || save == 0) { *why = "save client not created yet"; return false; }
    if (!ReadU32(save + 0x10, &busy)) { *why = "save client unreadable"; return false; }
    if (busy != 0) { *why = "a save request is already in flight"; return false; }
    if (!ReadU32(save + 0xC, &obj) || obj == 0) { *why = "request object missing"; return false; }
    if (!ReadU32(obj, &vtable) || !ReadU32(vtable + g_lay.slot_off, &slot_fn)) {
        *why = "request object vtable unreadable"; return false;
    }
    std::uintptr_t fwd = FollowJumps(slot_fn);
    std::uint8_t head[4] = {};
    if (!g_api->read_memory(reinterpret_cast<const void*>(fwd), head, 4) ||
        head[0] != 0x8B || head[1] != 0x49 || head[3] != 0xE9) {
        *why = "dispatch self-check failed (slot is not the expected forwarder)"; return false;
    }
    std::int32_t rel = 0;
    if (!g_api->read_memory(reinterpret_cast<const void*>(fwd + 4), &rel, 4) ||
        !JumpsReach(fwd + 8 + static_cast<std::uintptr_t>(rel), g_base + g_upload_rva)) {
        *why = "dispatch self-check failed (slot does not forward to the upload)"; return false;
    }
    if (!ReadU32(obj + head[2], &self) || self == 0) { *why = "upload object missing"; return false; }
    *out_this = self;
    *out_a1 = g_uc + g_lay.userdata_off;
    *out_a2 = g_uc + g_lay.arg2_off;
    return true;
}

static std::uint32_t g_last_gate60 = 0xFFFFFFFF;
static std::uint32_t g_last_gate64 = 0xFFFFFFFF;

static void WatchUploadGate() {
    std::uint32_t save = 0, client = 0;
    if (!g_lay.ok || !ReadU32(g_lay.save_global, &save) || save == 0) return;
    if (!ReadU32(save + 0xC, &client) || client == 0) return;
    std::uint32_t g60 = 0, g64 = 0;
    ReadU32(client + 0x60, &g60);
    ReadU32(client + 0x64, &g64);
    if (g60 != g_last_gate60 || g64 != g_last_gate64) {
        g_last_gate60 = g60;
        g_last_gate64 = g64;
        char msg[128];
        std::snprintf(msg, sizeof(msg),
            "gate watch: client=0x%08X +0x60=0x%08X +0x64=0x%08X", client, g60, g64);
        g_api->log(kModName, msg);
    }
}

static std::uintptr_t SourceListField() {
    return g_lay.ok ? g_uc + g_lay.userdata_off + g_lay.list_off : 0;
}

// The per-credit playlog source list the request builder reads. The field
// holds a POINTER TO a separate list object (circular sentinel: empty when
// *list_obj == list_obj).
static std::uint32_t CountList(std::uintptr_t field, std::uint32_t* list_obj_out) {
    std::uint32_t list_obj = 0, count = 0;
    if (field && ReadU32(field, &list_obj) && list_obj != 0) {
        std::uint32_t cur = 0;
        ReadU32(list_obj, &cur);
        while (cur != list_obj && cur != 0 && count < 64) {
            ++count;
            if (!ReadU32(cur, &cur)) break;
        }
    }
    *list_obj_out = list_obj;
    return count;
}

static std::uintptr_t LiveListField() {
    return g_lay.ok && g_lay.live_off ? g_uc + g_lay.live_off + g_lay.list_off : 0;
}

static void LogPlaylogSourceListState(const char* when) {
    std::uint32_t snap_obj = 0, live_obj = 0;
    std::uint32_t snap = CountList(SourceListField(), &snap_obj);
    std::uint32_t live = CountList(LiveListField(), &live_obj);
    char msg[192];
    std::snprintf(msg, sizeof(msg),
        "playlog lists %s: snapshot=%u (0x%08X) live=%u (0x%08X)",
        when, snap, snap_obj, live, live_obj);
    g_api->log(kModName, msg);
}

static void WatchUserClientCtrl() {
    if (g_uc == 0) return;
    VerifyUcVtable();
    if (g_uc == 0) return; // cleared by VerifyUcVtable on mismatch
    std::uint32_t now = GetTickCount();
    if (now - g_last_watch_tick < 1000) return;
    g_last_watch_tick = now;

    WatchUploadGate();

    static std::uint32_t last_snap = 0xFFFFFFFF, last_live = 0xFFFFFFFF;
    std::uint32_t snap_obj = 0, live_obj = 0;
    std::uint32_t snap = CountList(SourceListField(), &snap_obj);
    std::uint32_t live = CountList(LiveListField(), &live_obj);
    if (snap != last_snap || live != last_live) {
        last_snap = snap;
        last_live = live;
        LogPlaylogSourceListState("changed");
    }
}

static std::uint32_t g_probe_hits[3] = {};

static void ProbeLog(std::uint32_t id, const char* text) {
    std::uint32_t hits = ++g_probe_hits[id];
    if (hits <= 20 || hits % 50 == 0) {
        char msg[256];
        std::snprintf(msg, sizeof(msg), "probe hit #%lu: %s",
            static_cast<unsigned long>(hits), text);
        g_api->log(kModName, msg);
    }
}

static void OnSectionCopy(RegisterContext& ctx, void*) {
    std::uint32_t name_ptr = 0, ret = 0;
    ReadU32(ctx.esp + 4, &name_ptr);
    ReadU32(ctx.esp, &ret);
    char name[48] = {0};
    if (name_ptr) {
        g_api->read_memory(reinterpret_cast<const void*>(name_ptr), name, sizeof(name) - 1);
        name[sizeof(name) - 1] = '\0';
    }
    char text[192];
    std::snprintf(text, sizeof(text),
        "section_copy this=0x%08X name=\"%s\" caller_rva=0x%lX",
        ctx.ecx, name_ptr ? name : "?",
        ret ? static_cast<unsigned long>(ret - g_base) : 0ul);
    ProbeLog(2, text);
}

// Fires when the upload function runs (the game's own call AND ours - the
// hook cannot tell them apart). At function entry esp points at the return
// address, so the two stack args are at esp+4/8 - and [esp] is the return
// address into the credit-end orchestrator, which is the static-analysis
// anchor for finding the staging code.
static void LogBytes(const char* label, const std::uint8_t* data, std::uint32_t length) {
    constexpr std::uint32_t kMax = 220;
    char text[kMax + 1];
    std::uint32_t n = length < kMax ? length : kMax;
    for (std::uint32_t i = 0; i < n; ++i) {
        std::uint8_t c = data[i];
        text[i] = (c >= 0x20 && c < 0x7F) ? static_cast<char>(c) : '.';
    }
    text[n] = '\0';
    char msg[320];
    std::snprintf(msg, sizeof(msg), "%s (%u bytes): %s%s",
        label, length, text, length > kMax ? "..." : "");
    g_api->log(kModName, msg);
}

// Diagnostic mid-hook at upload_fn+0x5F: right before the request is
// submitted, the built payload sits in a std::string at [ebp-0x28]
// (layout locked by the same signature that found the function).
// De-duplication for the game's own credit-end save (2026-09-29). That save
// still has to run (rewards, cosmetics, profile), but its playlog list holds
// every track of the credit - including those already accepted one by one.
// At the submitter's entry (OnGameUpload) the accepted ones are unlinked
// from the snapshot list; at +0x5F (body built, not yet sent -
// OnUploadSubmit) they're relinked, so the game's list is intact again
// before anything else touches or frees it. Positions match between the
// live list and the snapshot (the snapshot is an in-order copy).
static bool g_accepted[128] = {};      // [i] = live track #i accepted this credit
static std::uint32_t g_pending_index = 0;
static std::uint32_t* g_unlinked[128];
static int g_unlinked_count = 0;
static std::uint32_t* g_unlinked_size = nullptr;

static void UnlinkAcceptedFromSnapshot() {
    g_unlinked_count = 0;
    std::uintptr_t field = SourceListField();
    std::uint32_t head = 0;
    if (!field || !ReadU32(field, &head) || head == 0) return;
    std::uint32_t* sentinel = reinterpret_cast<std::uint32_t*>(head);
    g_unlinked_size = reinterpret_cast<std::uint32_t*>(field + 4);
    std::uint32_t before = *g_unlinked_size;
    std::uint32_t* node = reinterpret_cast<std::uint32_t*>(sentinel[0]);
    for (std::uint32_t i = 1; node != sentinel && i < 128; ++i) {
        std::uint32_t* next = reinterpret_cast<std::uint32_t*>(node[0]);
        if (g_accepted[i]) {
            std::uint32_t* prev = reinterpret_cast<std::uint32_t*>(node[1]);
            prev[0] = reinterpret_cast<std::uint32_t>(next);
            next[1] = reinterpret_cast<std::uint32_t>(prev);
            --*g_unlinked_size;
            g_unlinked[g_unlinked_count++] = node;
        }
        node = next;
    }
    if (g_unlinked_count) {
        char msg[128];
        std::snprintf(msg, sizeof(msg),
            "credit-end save: left out %d track(s) already uploaded (%u -> %u in this request)",
            g_unlinked_count, before, *g_unlinked_size);
        g_api->log(kModName, msg);
    }
}

static void RelinkSnapshot() {
    for (int k = g_unlinked_count - 1; k >= 0; --k) {
        std::uint32_t* node = g_unlinked[k];
        reinterpret_cast<std::uint32_t*>(node[1])[0] = reinterpret_cast<std::uint32_t>(node);
        reinterpret_cast<std::uint32_t*>(node[0])[1] = reinterpret_cast<std::uint32_t>(node);
        ++*g_unlinked_size;
    }
    if (g_unlinked_count) g_api->log(kModName, "credit-end save: snapshot list restored");
    g_unlinked_count = 0;
}

static void DumpClientState(const char* when, std::uint32_t client);

static void OnUploadSubmit(RegisterContext& ctx, void*) {
    RelinkSnapshot();
    DumpClientState("at submit", g_ctx_this ? g_ctx_this : ctx.ecx);
    std::uint32_t len = 0, cap = 0, ptr = 0;
    std::uintptr_t frame = ctx.ebp;
    if (!g_api->read_memory(reinterpret_cast<const void*>(frame - 0x18), &len, 4) ||
        !g_api->read_memory(reinterpret_cast<const void*>(frame - 0x14), &cap, 4)) {
        g_api->log(kModName, "request dump: frame unreadable");
        return;
    }
    std::uintptr_t str_addr = (cap >= 16)
        ? (g_api->read_memory(reinterpret_cast<const void*>(frame - 0x28), &ptr, 4) ? ptr : 0)
        : (frame - 0x28);
    if (str_addr == 0 || len > (1u << 20)) {
        char msg[96];
        std::snprintf(msg, sizeof(msg), "request dump: suspicious len=%u cap=%u", len, cap);
        g_api->log(kModName, msg);
        return;
    }
    if (len == 0) {
        g_api->log(kModName, "request dump: empty body");
        return;
    }

    static std::uint8_t buf[65536];
    std::uint32_t n = len < sizeof(buf) ? len : static_cast<std::uint32_t>(sizeof(buf));
    if (!g_api->read_memory(reinterpret_cast<const void*>(str_addr), buf, n)) {
        g_api->log(kModName, "request dump: body unreadable");
        return;
    }

    // Full-body capture for offline field mapping (2026-09-28 investigation:
    // matching JSON field values against known TrackResult data to nail the
    // exact per-track breakdown struct offsets, instead of guessing from
    // decompiled pseudocode). Static counter so repeat uploads in one
    // session don't overwrite each other.
    if (g_request_dump) {
        static int dump_seq = 0;
        char path[MAX_PATH];
        std::snprintf(path, sizeof(path), "%sscore_upload_request_dump_%03d.json",
            g_mod_dir, ++dump_seq);
        FILE* f = std::fopen(path, "wb");
        if (f) {
            std::fwrite(buf, 1, n, f);
            std::fclose(f);
            char msg[MAX_PATH + 64];
            std::snprintf(msg, sizeof(msg), "request dump: wrote %u of %u bytes to %s",
                n, len, path);
            g_api->log(kModName, msg);
        } else {
            g_api->log(kModName, "request dump: failed to open dump file for writing");
        }
    }

    // Section census: which parts of the upsert payload are actually filled.
    static const char* kMarkers[] = {
        "\"userPlaylogList\":[", "\"userMusicList\":[", "\"musicId\"",
        "\"userData\":[", "\"playerRating\"", "\"userCharacterList\":[",
    };
    char census[256] = {0};
    std::size_t used = 0;
    for (const char* marker : kMarkers) {
        bool found = false;
        std::size_t mlen = std::strlen(marker);
        for (std::uint32_t i = 0; i + mlen <= n; ++i) {
            if (std::memcmp(buf + i, marker, mlen) == 0) { found = true; break; }
        }
        if (found) {
            used += std::snprintf(census + used, sizeof(census) - used, " %s", marker);
        }
    }

    char msg[512];
    std::snprintf(msg, sizeof(msg), "request dump: total=%u bytes, sections present:%s",
        len, census[0] ? census : " (none)");
    g_api->log(kModName, msg);
    LogBytes("request head", buf, n > 300 ? 300 : n);
}

// Dumps the upload gate fields and the first userData list heads around the
// snapshot, to see what the staging step touches.
static void DumpClientState(const char* when, std::uint32_t client) {
    std::uint32_t g60 = 0, g64 = 0;
    ReadU32(client + 0x60, &g60);
    ReadU32(client + 0x64, &g64);
    char msg[160];
    std::snprintf(msg, sizeof(msg),
        "client state %s: +0x60=0x%08X +0x64=0x%08X", when, g60, g64);
    g_api->log(kModName, msg);

    if (g_ctx_arg1 == 0) return;
    for (std::uint32_t off = 0x40; off <= 0x6C; off += 4) {
        std::uint32_t v = 0;
        ReadU32(g_ctx_arg1 + off, &v);
        std::snprintf(msg, sizeof(msg), "userData+0x%02X = 0x%08X %s", off, v, when);
        g_api->log(kModName, msg);
    }
}

static void OnGameUpload(RegisterContext& ctx, void*) {
    std::uint32_t arg1 = 0, arg2 = 0;
    bool ok1 = g_api->read_memory(
        reinterpret_cast<const void*>(ctx.esp + 4), &arg1, sizeof(arg1));
    bool ok2 = g_api->read_memory(
        reinterpret_cast<const void*>(ctx.esp + 8), &arg2, sizeof(arg2));
    if (!ok1 || !ok2) {
        g_api->log(kModName, "mid-hook fired but stack args unreadable - context not captured");
        return;
    }
    if (g_lay.ok && g_uc != 0 && arg1 == g_uc + g_lay.userdata_off) {
        UnlinkAcceptedFromSnapshot();
    }
    g_ctx_this = ctx.ecx;
    g_ctx_arg1 = arg1;
    g_ctx_arg2 = arg2;
    g_have_ctx = true;

    std::uint32_t ret = 0;
    g_api->read_memory(reinterpret_cast<const void*>(ctx.esp), &ret, sizeof(ret));

    char msg[224];
    std::snprintf(msg, sizeof(msg),
        "captured upload context: this=0x%08X arg1=0x%08X arg2=0x%08X thread=%lu"
        " caller_rva=0x%lX",
        ctx.ecx, arg1, arg2, GetCurrentThreadId(),
        ret ? static_cast<unsigned long>(ret - g_base) : 0ul);
    g_api->log(kModName, msg);

    if (g_uc != 0) {
        LogPlaylogSourceListState("at upload entry (before request builder consumes it)");
    }

    // Validation of the boot-time derivation against the game's own call
    // (the step runner only sets its 0x96 busy mark after this returns).
    if (g_lay.ok && g_uc != 0 && arg1 == g_uc + g_lay.userdata_off) {
        std::uint32_t save = 0, obj = 0, self = 0;
        ReadU32(g_lay.save_global, &save);
        if (save) ReadU32(save + 0xC, &obj);
        if (obj) ReadU32(obj + 4, &self);
        const std::uint32_t a1 = g_uc + g_lay.userdata_off;
        const std::uint32_t a2 = g_uc + g_lay.arg2_off;
        const bool match = self == ctx.ecx && a1 == arg1 && a2 == arg2;
        char vmsg[192];
        std::snprintf(vmsg, sizeof(vmsg),
            "derived context %s: this=0x%08X arg1=0x%08X arg2=0x%08X",
            match ? "MATCHES the game's own call" : "MISMATCH vs the game's own call",
            self, a1, a2);
        g_api->log(kModName, vmsg);
    }

    DumpClientState("at upload entry", ctx.ecx);
}

static void DoUpload(const char* trigger) {
    if (!g_have_ctx) {
        char msg[160];
        std::snprintf(msg, sizeof(msg),
            "%s but no upload context yet (first credit) - "
            "game's own credit-end upload will cover it", trigger);
        g_api->log(kModName, msg);
        return;
    }

    char msg[192];
    std::snprintf(msg, sizeof(msg),
        "requesting per-track upload (%s, thread=%lu)",
        trigger, GetCurrentThreadId());

    __try {
        UploadFn fn = reinterpret_cast<UploadFn>(g_base + g_upload_rva);
        fn(reinterpret_cast<void*>(g_ctx_this), g_ctx_arg1, g_ctx_arg2);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        g_enabled = false;
        g_api->log(kModName,
            "upload call crashed - mod disabled for this session "
            "(game's credit-end upload still works)");
        return;
    }
    g_api->log(kModName, msg);
}

// Per-track upload, reusing the game's own credit-end machinery (2026-09-28).
// The live userData (UC+live_off) gets each finished track appended to its
// playlog list right after the track ends (verified live: 1 -> 2 -> 3). At
// credit end the game runs `convert(live, tmp)` to build an upload userData,
// then uploads it. This does the same thing mid-credit, into our own buffer,
// with tmp's playlog list temporarily trimmed to the LAST node - the real
// record of the track just played, no field mapping involved - then restores
// the links and destroys tmp with the game's own destructor (so every
// allocation is freed by the allocator that made it).
//
// PRIVATE-SERVER TESTING ONLY - F9, off by default. Known consequence: the
// game's own credit-end save still sends every track of the credit again,
// so each track reaches the server twice unless the server de-duplicates.
static bool g_track_upload_enabled = false;

using ConvertFn = void*(__thiscall*)(void* live, void* out);
using DtorFn = void(__thiscall*)(void* self);

struct TrimState {
    std::uint32_t* sentinel = nullptr;
    std::uint32_t* last = nullptr;
    std::uint32_t* size = nullptr;
    std::uint32_t saved_first = 0, saved_last_prev = 0, saved_size = 0;
    bool trimmed = false;
};

// MSVC std::list: field = {head sentinel*, size}; node = {next, prev, value}.
static bool TrimToLastNode(std::uintptr_t list_field, TrimState& t) {
    std::uint32_t head = 0, size = 0;
    if (!ReadU32(list_field, &head) || head == 0 || !ReadU32(list_field + 4, &size) || size == 0) {
        return false;
    }
    t.sentinel = reinterpret_cast<std::uint32_t*>(head);
    t.last = reinterpret_cast<std::uint32_t*>(t.sentinel[1]);
    t.size = reinterpret_cast<std::uint32_t*>(list_field + 4);
    t.saved_first = t.sentinel[0];
    t.saved_last_prev = t.last[1];
    t.saved_size = size;
    t.sentinel[0] = reinterpret_cast<std::uint32_t>(t.last);
    t.last[1] = head;
    *t.size = 1;
    t.trimmed = true;
    return true;
}

static void UndoTrim(TrimState& t) {
    if (!t.trimmed) return;
    t.sentinel[0] = t.saved_first;
    t.last[1] = t.saved_last_prev;
    *t.size = t.saved_size;
    t.trimmed = false;
}

static void SafeDestroy(std::uint8_t* tmp) {
    __try {
        reinterpret_cast<DtorFn>(g_lay.dtor_fn)(tmp);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

// Follows the game's own UpsertUserAll protocol on [save+0x10]: the step
// runner refuses unless it's 0, dispatches, and marks 0x96; the network
// layer later sets 0x97 (done) or 0xC8 (failed); the poll consumes that and
// resets it to 0. The game only polls for requests it started itself, so we
// poll ours (PollOwnRequest) - leaving it at 0x97 blocks every later save,
// including the game's own at credit end.
using StepFn = bool(__thiscall*)(void* save, std::uint32_t a1, std::uint32_t a2);
using PollFn = int(__thiscall*)(void* save, std::uint32_t* out);

static std::uint32_t g_pending_save = 0;
static std::uint32_t g_pending_since = 0;

static std::uint32_t ConvertTrimUpload(std::uint8_t* tmp, std::uint32_t save, std::uint32_t arg2) {
    // 0 = converter faulted, 1 = live list empty, 2 = step faulted,
    // 3 = dispatched, 4 = step refused (a save is in flight)
    __try {
        reinterpret_cast<ConvertFn>(g_lay.convert_fn)(
            reinterpret_cast<void*>(g_uc + g_lay.live_off), tmp);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
    std::uint32_t result = 1;
    TrimState trim;
    __try {
        if (TrimToLastNode(reinterpret_cast<std::uintptr_t>(tmp) + g_lay.list_off, trim)) {
            result = 2;
            __try {
                bool dispatched = reinterpret_cast<StepFn>(g_lay.step_fn)(
                    reinterpret_cast<void*>(save), reinterpret_cast<std::uint32_t>(tmp), arg2);
                result = dispatched ? 3 : 4;
            } __except (EXCEPTION_EXECUTE_HANDLER) {
            }
        }
    } __finally {
        UndoTrim(trim);
        SafeDestroy(tmp);
    }
    return result;
}

static int SafePoll(std::uint32_t save, std::uint32_t* out) {
    __try {
        return reinterpret_cast<PollFn>(g_lay.poll_fn)(reinterpret_cast<void*>(save), out);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return -1;
    }
}

// Game thread, every tick while one of our requests is outstanding.
static void PollOwnRequest() {
    if (!g_pending_save) return;
    std::uint32_t code = 0;
    int r = SafePoll(g_pending_save, &code);
    if (r == 2) {
        if (GetTickCount() - g_pending_since < 20000) return;
        // No answer in 20 s: release the gate the way the failure path does,
        // so the game's own credit-end save can never be blocked by us.
        std::uint32_t* state = reinterpret_cast<std::uint32_t*>(g_pending_save + 0x10);
        if (*state == 0x96) *state = 0;
        g_api->log(kModName, "track upload: no server answer in 20 s - save gate released");
        g_pending_save = 0;
        return;
    }
    if (r == 1 && g_pending_index < 128) g_accepted[g_pending_index] = true;
    char msg[128];
    std::snprintf(msg, sizeof(msg), "track upload: server %s (poll=%d code=%u)",
        r == 1 ? "accepted" : r == 0 ? "reported failure" : "poll faulted", r, code);
    g_api->log(kModName, msg);
    g_pending_save = 0;
}

static void DoLiveTrackUpload(const char* trigger) {
    std::uint32_t self = 0, snapshot = 0, arg2 = 0, save = 0;
    const char* why = "";
    if (!g_lay.live_off || !g_lay.convert_fn || !g_lay.dtor_fn || !g_lay.step_fn || !g_lay.poll_fn) {
        g_api->log(kModName, "track upload: converter/step/poll not resolved on this build - skipping");
        return;
    }
    if (g_pending_save) {
        g_api->log(kModName, "track upload: previous upload still awaiting its answer - skipping");
        return;
    }
    if (!ResolveUploadContext(&self, &snapshot, &arg2, &why) ||
        !ReadU32(g_lay.save_global, &save) || save == 0) {
        char msg[160];
        std::snprintf(msg, sizeof(msg), "track upload: context unavailable (%s) - skipping", why);
        g_api->log(kModName, msg);
        return;
    }
    std::uint32_t list_obj = 0;
    std::uint32_t live_count = CountList(LiveListField(), &list_obj);
    if (live_count == 0) {
        g_api->log(kModName, "track upload: no track played yet this credit - skipping");
        return;
    }

    // Covers both known builds' userData (0x798 on 2.50, 0x688 on 2.47).
    alignas(16) static std::uint8_t tmp[0x1000];
    std::memset(tmp, 0, sizeof(tmp));

    char msg[192];
    std::snprintf(msg, sizeof(msg),
        "track upload (%s): sending the last of %u live track(s), this=0x%08X arg2=0x%08X",
        trigger, live_count, self, arg2);
    g_api->log(kModName, msg);

    static const char* kOutcome[] = {
        "converter faulted - nothing sent", "live list empty after convert - nothing sent",
        "step call faulted (list restored, temporary destroyed)", "dispatched, awaiting answer",
        "step refused - a save is already in flight"};
    std::uint32_t r = ConvertTrimUpload(tmp, save, arg2);
    if (r == 3) {
        g_pending_save = save;
        g_pending_index = live_count;
        g_pending_since = GetTickCount();
    }
    std::snprintf(msg, sizeof(msg), "track upload: %s", kOutcome[r]);
    g_api->log(kModName, msg);
}

// Manual, deliberate trigger only - F9, edge-detected (fires once per
// press, not once per frame held). The frame-tick-based OnResultSlot hook
// was tried first and rejected: slots 5/7 fire every frame throughout the
// whole session, so an 8-second cooldown there still means firing
// during arbitrary gameplay/loading moments - exactly the reentrancy hazard
// that already broke the game's own credit-end save once before (same
// doc, "Failure mode 2"). No safe automatic trigger point is known for
// this; requiring a manual key press at a moment the tester controls is
// the deliberately conservative choice until one is found.
// on_frame runs on the render thread: it only records the key press. The
// upload itself always runs on the game thread (TrackUploadTick), the same
// rule quick_retry follows for every game action.
static volatile LONG g_f9_requested = 0;
static bool g_auto_track_upload = false;

static void OnFrame(void*, void*) {
    static bool key_was_down = false;
    bool key_is_down = (GetAsyncKeyState(VK_F9) & 0x8000) != 0;
    if (key_is_down && !key_was_down && g_track_upload_enabled) {
        InterlockedExchange(&g_f9_requested, 1);
    }
    key_was_down = key_is_down;
}

// Game thread, once per frame (result-screen object's per-frame slots).
// Automatic mode fires once per newly finished track: when the live
// playlog list grows (the game appends right as a track ends), wait a few
// seconds so we're settled on the result screen, then upload that track.
// Never timer-driven, never from the credit-end teardown slot - the live
// list only grows at track end, and the step runner's busy gate
// (ResolveUploadContext) refuses while the game's own save is in flight.
static void TrackUploadTick() {
    PollOwnRequest();
    if (InterlockedExchange(&g_f9_requested, 0)) {
        DoLiveTrackUpload("manual F9 press");
    }
    if (!g_auto_track_upload || !g_lay.live_off) return;

    static std::uint32_t last_check = 0, uploaded = 0, pending_since = 0;
    std::uint32_t now = GetTickCount();
    if (now - last_check < 250) return;
    last_check = now;

    std::uint32_t list_obj = 0;
    std::uint32_t count = CountList(LiveListField(), &list_obj);
    if (count < uploaded) {
        uploaded = count; // credit ended, the game reset the live list
        std::memset(g_accepted, 0, sizeof(g_accepted));
        pending_since = 0;
    }
    if (count <= uploaded) return;
    if (pending_since == 0) {
        pending_since = now;
        return;
    }
    if (now - pending_since < 3000) return;
    // Wait (don't consume the track) while any save - ours or the game's -
    // is in flight; it's retried on a later tick once the gate is back to 0.
    std::uint32_t save = 0, gate = 1;
    if (g_pending_save || !ReadU32(g_lay.save_global, &save) || save == 0 ||
        !ReadU32(save + 0x10, &gate) || gate != 0) {
        return;
    }
    pending_since = 0;
    uploaded = count; // marked first: a failing upload is logged, never retried in a loop
    DoLiveTrackUpload("auto after track");
}

// Any activity of the result screen's state machine = a result screen is
// being shown. Slot hits are logged (throttled) to learn the slot semantics;
// the upload itself is rate-limited so one screen = one request.
static void OnResultSlot(RegisterContext& ctx, void* user_data) {
    std::uint32_t slot = static_cast<std::uint32_t>(
        reinterpret_cast<std::uintptr_t>(user_data));
    std::uint32_t hits = ++g_slot_hits[slot];
    WatchUserClientCtrl();
    if (slot == 5 || slot == 7) {
        TrackUploadTick();
    }
    if (hits <= 3 || hits % 100 == 0) {
        char msg[128];
        std::snprintf(msg, sizeof(msg),
            "result-screen slot %u hit #%u (this=0x%08X thread=%lu)",
            slot, hits, ctx.ecx, GetCurrentThreadId());
        g_api->log(kModName, msg);
    }

    if (!g_trigger_uploads) {
        return;
    }
    std::uint32_t now = GetTickCount();
    if (now - g_last_upload_tick < kUploadCooldownMs) {
        return;
    }
    g_last_upload_tick = now;

    char trigger[48];
    std::snprintf(trigger, sizeof(trigger), "result screen slot %u", slot);
    DoUpload(trigger);
}

// Temporary diagnostics: confirm which requests actually leave and what the
// server answers, while the per-track timing is being validated.
static void OnNetworkSent(const std::uint8_t*, std::uint32_t body_length,
                          const char* endpoint, void*) {
    if (endpoint && endpoint[0]) {
        char msg[192];
        std::snprintf(msg, sizeof(msg), "net sent: %s (%u bytes, thread=%lu)",
            endpoint, body_length, GetCurrentThreadId());
        g_api->log(kModName, msg);
    }
}

static void OnNetworkReceived(const std::uint8_t* body, std::uint32_t body_length,
                              const char* endpoint, void*) {
    if (endpoint && endpoint[0]) {
        char msg[192];
        std::snprintf(msg, sizeof(msg), "net recv: %s (%u bytes, thread=%lu)",
            endpoint, body_length, GetCurrentThreadId());
        g_api->log(kModName, msg);
        if (body && body_length > 0 && strstr(endpoint, "UpsertUserAll")) {
            LogBytes("upsert response", body, body_length);
        }
    }
}

// Crashes are logged by the loader (one log for the loader and every mod).
extern "C" __declspec(dllexport) void ModOnLoad(const ModAPI* api) {
    g_api = api;

    // Every player setting is read here, unconditionally, so the loader
    // writes all of them (with their defaults) into modLoaderConfig.ini.
    g_enabled = api->get_config_int(kModName, "enabled", 1) != 0;
    const bool auto_upload = api->get_config_int(kModName, "auto_track_upload", 1) != 0;
    const bool f9_upload = api->get_config_int(kModName, "f9_track_upload", 0) != 0;
    g_request_dump = api->get_config_int(kModName, "request_dump", 0) != 0;
    g_trigger_uploads = false;  // legacy experiment, not a setting any more
    g_track_upload_enabled = g_enabled && f9_upload;
    g_auto_track_upload = g_enabled && auto_upload;
    {
        char msg[160];
        std::snprintf(msg, sizeof(msg),
            "config: enabled=%d auto_track_upload=%d f9_track_upload=%d request_dump=%d (built %s %s)",
            g_enabled ? 1 : 0, auto_upload ? 1 : 0, f9_upload ? 1 : 0, g_request_dump ? 1 : 0, __DATE__, __TIME__);
        api->log(kModName, msg);
    }
    if (g_auto_track_upload) {
        api->log(kModName,
            "AUTO TRACK UPLOAD ENABLED - each finished track is uploaded ~3 s after it ends");
    }
    if (!g_enabled) {
        api->log(kModName,
            "disabled by config - passive observation only "
            "(modLoaderConfig.ini [score_upload] enabled=1 to activate)");
    }
    if (g_track_upload_enabled) {
        api->log(kModName,
            "F9 TRACK UPLOAD ENABLED - uploads the last track played this "
            "credit through the game's own converter + upload. Private-server "
            "testing only.");
    }

    g_base = api->get_module_base();
    g_upload_rva = api->scan_pattern(kModName, kUploadFunctionSignature, 0);
    if (g_upload_rva == 0) {
        api->log(kModName,
            "upload function signature not found on this build - mod inactive");
        return;
    }
    if (api->scan_pattern(kModName, kUploadFunctionSignature, g_upload_rva + 1) != 0) {
        api->log(kModName,
            "upload function signature is not unique on this build - mod inactive");
        return;
    }

    ResolveLayout();

    if (!api->install_mid_hook(kModName, g_upload_rva, &OnGameUpload, nullptr)) {
        api->log(kModName, "failed to hook upload function - mod inactive");
        return;
    }
    if (!api->install_mid_hook(kModName, g_upload_rva + 0x5F, &OnUploadSubmit, nullptr)) {
        api->log(kModName, "failed to hook request submit point - body dump unavailable");
    }

    g_uc_vtable = api->resolve_class_vtable("projView::UserClientCtrl");
    if (g_uc_vtable != 0) {
        char msg[96];
        std::snprintf(msg, sizeof(msg),
            "projView::UserClientCtrl vtable resolved: 0x%08IX (ctor capture self-verified)",
            g_uc_vtable);
        api->log(kModName, msg);
    } else {
        api->log(kModName,
            "projView::UserClientCtrl not found via RTTI on this build - "
            "ctor capture unverified, trusting the AOB signature alone");
    }

    struct ProbeDef {
        const char* name;
        const char* signature;
        MidHookCallback callback;
    };
    static const ProbeDef kProbes[] = {
        {"section_copy", kSectionCopySignature, &OnSectionCopy},
        {"ucc_ctor", kUserClientCtrlCtorSignature, &OnUserClientCtrlCtor},
    };
    for (const ProbeDef& probe : kProbes) {
        std::uintptr_t rva = api->scan_pattern(kModName, probe.signature, 0);
        if (rva == 0 ||
            api->scan_pattern(kModName, probe.signature, rva + 1) != 0) {
            char msg[96];
            std::snprintf(msg, sizeof(msg), "probe %s: signature missing/not unique", probe.name);
            api->log(kModName, msg);
            continue;
        }
        if (!api->install_mid_hook(kModName, rva, probe.callback, nullptr)) {
            char msg[96];
            std::snprintf(msg, sizeof(msg), "probe %s: hook failed", probe.name);
            api->log(kModName, msg);
            continue;
        }
        char msg[96];
        std::snprintf(msg, sizeof(msg), "probe %s hooked at RVA 0x%IX", probe.name, rva);
        api->log(kModName, msg);
    }

    std::uintptr_t vtable =
        api->resolve_class_vtable("projView::PlayMusicResultScoreObject::Impl");
    if (vtable == 0) {
        api->log(kModName,
            "result screen class not found on this build - slot probe inactive");
    } else {
        std::uint32_t hooked = 0;
        for (std::uint32_t slot = kResultSlotFirst; slot < kResultSlotCount; ++slot) {
            std::uint32_t fn_addr = 0;
            if (!api->read_memory(
                    reinterpret_cast<const void*>(vtable + slot * 4),
                    &fn_addr, sizeof(fn_addr)) || fn_addr == 0) {
                continue;
            }
            std::uintptr_t rva = fn_addr - g_base;
            void* user = reinterpret_cast<void*>(static_cast<std::uintptr_t>(slot));
            if (api->install_mid_hook(kModName, rva, &OnResultSlot, user)) {
                ++hooked;
            }
        }
        char slotmsg[96];
        std::snprintf(slotmsg, sizeof(slotmsg), "%u result-screen slots hooked", hooked);
        api->log(kModName, slotmsg);
    }

    api->on_network_sent(&OnNetworkSent, nullptr);
    api->on_network_received(&OnNetworkReceived, nullptr);

    if (g_track_upload_enabled) {
        if (!api->on_frame(&OnFrame, nullptr)) {
            api->log(kModName, "track upload enabled but on_frame hook failed - F9 trigger inactive");
        } else {
            api->log(kModName, "press F9 after a track to upload it immediately");
        }
    }

    char msg[160];
    std::snprintf(msg, sizeof(msg),
        "loaded - upload function at RVA 0x%IX, observation mode%s",
        g_upload_rva, g_trigger_uploads ? " + TRIGGERING UPLOADS" : " (no uploads triggered)");
    api->log(kModName, msg);
}
