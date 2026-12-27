#include "tracknum.h"

#include "derive.h"
#include "env.h"

#include <cstdint>
#include <cstring>

namespace fm::tracknum {

namespace {

derive::GapRead g_gap;
std::uint32_t g_cast_id = 0;   // the track number's cast, from the game's own setter call
int g_extra = 0;               // pixels added between digits

bool g_armed = false;          // the setter being run is the track number's
std::int32_t g_whole = 0;
std::uintptr_t g_data = 0;     // cast data already widened

bool ReadBytes(std::uintptr_t at, void* out, std::uint32_t len) {
    return api->read_memory(reinterpret_cast<const void*>(at), out, len);
}

std::uintptr_t FollowJumps(std::uintptr_t fn) {
    for (int i = 0; i < 8; ++i) {
        std::uint8_t op = 0;
        std::int32_t rel = 0;
        if (!ReadBytes(fn, &op, 1) || op != 0xE9 || !ReadBytes(fn + 1, &rel, 4)) break;
        fn = fn + 5 + static_cast<std::uintptr_t>(rel);
    }
    return fn;
}

// Exactly one match, or nothing.
std::uintptr_t ScanUnique(const char* what, const char* pattern) {
    const std::uintptr_t rva = api->scan_pattern(kModName, pattern, 0);
    if (!rva) {
        Log("track number: %s signature not found", what);
        return 0;
    }
    if (api->scan_pattern(kModName, pattern, rva + 1)) {
        Log("track number: %s signature is ambiguous", what);
        return 0;
    }
    return api->get_module_base() + rva;
}

// Entry of the game's "set number of cast" helper: stack = ret, layer, cast, whole.
void OnSetCastNumber(RegisterContext& ctx, void*) {
    std::uint32_t args[3] = {};
    g_armed = ReadBytes(ctx.esp + 4, args, sizeof(args)) && args[1] == g_cast_id;
    g_whole = static_cast<std::int32_t>(args[2]);
}

// Entry of the number cast's setNumber(whole, fraction, flag), run by the helper.
void OnSetNumber(RegisterContext& ctx, void*) {
    if (!g_armed) return;
    g_armed = false;
    std::int32_t whole = 0;
    std::uint32_t data = 0;
    if (!ReadBytes(ctx.esp + 4, &whole, 4) || whole != g_whole || !ReadBytes(ctx.ecx + g_gap.data_off, &data, 4) || !data ||
        data == g_data)
        return;
    std::int16_t gap = 0;
    if (!ReadBytes(data + g_gap.gap_off, &gap, 2)) return;
    const std::int16_t wider = static_cast<std::int16_t>(gap + g_extra);
    *reinterpret_cast<std::int16_t*>(data + g_gap.gap_off) = wider;
    g_data = data;
    Log("track number: digit gap %d -> %d", gap, wider);
}

// The vtable slot of surfride::SrNumberCast with the setNumber(int, double, bool) shape
// (`mov eax,[ecx+data]; movzx eax,word [eax+..]; cmp ax,5; jl +0xC`).
std::uintptr_t FindSetNumber() {
    const std::uintptr_t vtable = api->resolve_class_vtable("surfride::SrNumberCast");
    const std::uintptr_t base = api->get_module_base();
    static const std::uint8_t kHead[5] = {0x8B, 0x41, 0x0C, 0x0F, 0xB7};
    for (std::uint32_t slot = 0; vtable && slot < 64; ++slot) {
        std::uint32_t entry = 0;
        if (!ReadBytes(vtable + slot * 4, &entry, 4) || entry < base) break;
        const std::uintptr_t fn = FollowJumps(entry);
        std::uint8_t code[16] = {};
        if (ReadBytes(fn, code, sizeof(code)) && std::memcmp(code, kHead, sizeof(kHead)) == 0 && code[10] == 0x66 &&
            code[14] == 0x7C && code[15] == 0x0C && code[1] == 0x41 && code[2] == g_gap.data_off)
            return fn;
    }
    return 0;
}

} // namespace

bool Install(int extra_gap) {
    g_extra = extra_gap;
    if (g_extra == 0) return false;

    const std::uintptr_t gap_site = ScanUnique("digit gap", derive::kGapPattern);
    const std::uintptr_t track_site = ScanUnique("setter call", derive::kTrackSitePattern);
    if (!gap_site || !track_site) return false;

    std::uint8_t gap_code[derive::kGapLength] = {}, site_code[derive::kTrackSiteLength] = {};
    derive::TrackSite site;
    if (!ReadBytes(gap_site, gap_code, sizeof(gap_code)) || !derive::ParseGapRead(gap_code, sizeof(gap_code), g_gap) ||
        !ReadBytes(track_site, site_code, sizeof(site_code)) || !derive::ParseTrackSite(site_code, sizeof(site_code), site)) {
        Log("track number: code shape not recognised");
        return false;
    }
    g_cast_id = site.cast_id;

    std::int32_t rel = 0;
    const std::uintptr_t helper =
        ReadBytes(track_site + derive::kTrackSiteCall + 1, &rel, 4)
            ? FollowJumps(track_site + derive::kTrackSiteCall + 5 + static_cast<std::uintptr_t>(rel))
            : 0;
    const std::uintptr_t set_number = FindSetNumber();
    if (!helper || !set_number) {
        Log("track number: setter not found (helper %d, setNumber %d)", helper != 0, set_number != 0);
        return false;
    }

    const std::uintptr_t base = api->get_module_base();
    if (!api->install_mid_hook(kModName, helper - base, &OnSetCastNumber, nullptr) ||
        !api->install_mid_hook(kModName, set_number - base, &OnSetNumber, nullptr)) {
        Log("track number: hook failed");
        return false;
    }
    Log("track number: digits of 2-digit tracks get +%d", g_extra);
    return true;
}

} // namespace fm::tracknum
