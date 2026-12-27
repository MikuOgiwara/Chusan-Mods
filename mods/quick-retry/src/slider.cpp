#include "slider.h"

#include <chusan/modapi.h>

#include <windows.h>

#include <cstdio>
#include <cstring>

#include "config.h"
#include "log.h"

namespace qr::slider {

namespace {

constexpr const char* kSliderPattern =
    "04 5E C3 ?? ?? ?? ?? 74 0F 68 ?? ?? ?? ?? E8 ?? ?? ?? ?? 83 C4 04 5E C3 "
    "?? ?? ?? ?? ?? ?? ?? ?? 0F 10 42 13 0F 11 46 14";
// The first half of the copy (movups xmm0,[edx+3] ; movups [esi+4],xmm0) is left
// alone and not checked: another mod may have hooked it before this one loads.
constexpr unsigned kSiteOffset = 32;
constexpr std::uint8_t kSiteBytes[4] = {0x0F, 0x10, 0x42, 0x13};  // movups xmm0, [edx+0x13]

const ModAPI* g_api = nullptr;
volatile LONG g_mask = 0;
volatile LONG g_updates = 0;
std::uint32_t g_last_logged_mask = 0;

void OnSliderInput(RegisterContext& ctx, void*) {
    std::uint8_t cells[32] = {};
    if (!g_api->read_memory(reinterpret_cast<const void*>(ctx.edx + 3), cells, sizeof(cells))) return;
    const int threshold = config().slider_threshold;
    std::uint32_t mask = 0;
    for (unsigned i = 0; i < 32; ++i) {
        if (cells[i] >= threshold) mask |= 1u << i;
    }
    InterlockedExchange(&g_mask, static_cast<LONG>(mask));
    InterlockedIncrement(&g_updates);
}

void describe(std::uint32_t mask, char* out, std::size_t size) {
    int n = 0;
    out[0] = 0;
    for (unsigned i = 0; i < 32 && n >= 0 && static_cast<std::size_t>(n) < size; ++i) {
        if (mask & (1u << i)) n += std::snprintf(out + n, size - n, "%s%u", n ? "," : "", i + 1);
    }
    if (!out[0]) std::snprintf(out, size, "none");
}

} // namespace

bool init(const ModAPI* api) {
    g_api = api;
    const std::uintptr_t rva = api->scan_pattern(kModName, kSliderPattern, 0);
    if (!rva) {
        logf("slider: signature not found - card combos unavailable");
        return false;
    }
    std::uint8_t bytes[4] = {};
    const std::uintptr_t site = rva + kSiteOffset;
    if (!api->read_memory(reinterpret_cast<const void*>(api->get_module_base() + site), bytes, 4) ||
        std::memcmp(bytes, kSiteBytes, 4) != 0) {
        logf("slider: signature found but the instruction is not the expected one");
        return false;
    }
    if (!api->install_mid_hook(kModName, site, &OnSliderInput, nullptr)) {
        logf("slider: hook failed");
        return false;
    }
    logf("slider: hooked (threshold %d)", config().slider_threshold);
    return true;
}

std::uint32_t pressed_mask() {
    return static_cast<std::uint32_t>(g_mask);
}

void on_frame() {
    if (!config().slider_diag) return;
    const std::uint32_t mask = pressed_mask();
    if (mask == g_last_logged_mask) return;
    g_last_logged_mask = mask;
    char cells[128];
    describe(mask, cells, sizeof(cells));
    logf("slider diag: cells held: %s", cells);
}

} // namespace qr::slider
