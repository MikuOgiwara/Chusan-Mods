// patcher.dll - a mods/ folder mod applying the byte-patch catalog
// (patch_table.h/.cpp + generated patch_sigs.inc), gated per-patch by
// mods\modLoaderConfig.ini's [patcher] section (every catalog key is
// written there with its default on first run; an older mods\patches.ini,
// if present, provides those defaults). Patch sites are located by AOB signature at runtime -
// no hardcoded offsets except the legacy table (see patch_table.h), which
// is gated on exact build IDs. The actual verify-then-write is
// ModAPI::apply_patch; this file only locates sites and decides which
// patches to attempt, never writes memory itself.

#include <windows.h>

#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include "modapi.h"
#include "patch_table.h"

namespace {

const ModAPI* g_api;
constexpr const char* kSection = "patcher";

// Legacy per-patch file, only read to seed the defaults of a first run.
std::string LegacyIniPath() {
    char path[MAX_PATH] = {};
    GetModuleFileNameA(nullptr, path, MAX_PATH);
    std::string dir(path);
    auto const slash = dir.find_last_of("\\/");
    return (slash == std::string::npos ? std::string() : dir.substr(0, slash + 1)) + "mods\\patches.ini";
}

bool Enabled(const char* name) {
    int const legacy = IsPatchEnabled(LegacyIniPath(), name) ? 1 : 0;
    return g_api->get_config_int(kSection, name, legacy) != 0;
}

int IntValue(const char* key, int default_value) {
    return g_api->get_config_int(kSection, key, GetPatchIntValue(LegacyIniPath(), key, default_value));
}

std::string TextSetting(const char* key, const std::string& default_text) {
    char legacy[256] = {};
    GetPrivateProfileStringA("patches", key, default_text.c_str(), legacy, sizeof(legacy), LegacyIniPath().c_str());
    char text[256] = {};
    g_api->get_config_string(kSection, key, legacy, text, sizeof(text));
    return text;
}

std::vector<std::uint8_t> TextValue(const char* key, const std::string& default_text, int size) {
    std::string const text = TextSetting(key, default_text);
    std::vector<std::uint8_t> result(static_cast<size_t>(size), ' ');
    size_t const len = text.size();
    std::memcpy(result.data(), text.data(), len < result.size() ? len : result.size());
    return result;
}

// custom_free_play_text is not a value patch: the game's text storage is 9
// bytes, so the push at the "FREE PLAY" site is pointed at a buffer of ours
// instead (length is an imm8, 127 at most).
constexpr const char* kFreePlayKey = "custom_free_play_text";
constexpr const char* kFreePlayValueKey = "custom_free_play_text_value";
// The first two bytes (cmp al,1) are wildcards: force_free_play_text rewrites
// them (38 C0) and runs before this patch.
constexpr const char* kFreePlayPattern = "?? ?? 75 10 6A ?? 68 ?? ?? ?? ?? 8B CE E8 ?? ?? ?? ?? EB 51 6A 00 6A 02 FF 37";
char g_free_play_text[128];
static_assert(sizeof(void*) == 4, "the push imm32 below is a 32-bit pointer");

std::string OriginalText(const ValuePatchSig& sig) {
    return std::string(reinterpret_cast<const char*>(sig.original.data()), sig.original.size());
}

int OriginalInt(const ValuePatchSig& sig) {
    int value = 0;
    for (int i = 0; i < sig.size; ++i) value |= static_cast<int>(sig.original[static_cast<size_t>(i)]) << (8 * i);
    return value;
}

// Reads every key of the catalog once, whatever its state, so the loader
// writes all of them (with their defaults) into modLoaderConfig.ini.
void RegisterAllSettings() {
    for (const auto& sig : GetBytePatchSigs()) Enabled(sig.name);
    for (const auto& sig : GetValuePatchSigs()) {
        Enabled(sig.name);
        if (sig.is_text) {
            TextValue(sig.value_key, OriginalText(sig), sig.size);
        } else {
            IntValue(sig.value_key, OriginalInt(sig));
        }
    }
    for (const auto& patch : GetLegacyBytePatches()) Enabled(patch.name);
    Enabled(kFreePlayKey);
    TextSetting(kFreePlayValueKey, "FREE PLAY");
}

void GetCurrentBuildVersion(std::uint32_t& time_date_stamp, std::uint32_t& address_of_entry_point) {
    auto* base = reinterpret_cast<PBYTE>(GetModuleHandleA(nullptr));
    auto const dos = reinterpret_cast<PIMAGE_DOS_HEADER>(base);
    auto const nt = reinterpret_cast<PIMAGE_NT_HEADERS>(base + dos->e_lfanew);
    time_date_stamp = nt->FileHeader.TimeDateStamp;
    address_of_entry_point = nt->OptionalHeader.AddressOfEntryPoint;
}

// Inverse of the loader's file-offset resolution: scan_pattern returns an
// offset from the module base (RVA), apply_patch wants a raw file offset.
std::uintptr_t RvaToFileOffset(std::uintptr_t rva) {
    auto* base = reinterpret_cast<PBYTE>(GetModuleHandleA(nullptr));
    auto const dos = reinterpret_cast<PIMAGE_DOS_HEADER>(base);
    auto const nt = reinterpret_cast<PIMAGE_NT_HEADERS>(base + dos->e_lfanew);
    auto* section = IMAGE_FIRST_SECTION(nt);
    for (WORD i = 0; i < nt->FileHeader.NumberOfSections; ++i, ++section) {
        auto const va = static_cast<std::uintptr_t>(section->VirtualAddress);
        auto const raw_size = static_cast<std::uintptr_t>(section->SizeOfRawData);
        if (rva >= va && rva < va + raw_size) {
            return static_cast<std::uintptr_t>(section->PointerToRawData) + (rva - va);
        }
    }
    return rva;
}

// Scans for a pattern and requires it to be unique in the module - an
// ambiguous signature on an unknown build must never result in a patch at
// a guessed location. Returns the match offset from the module base, or 0.
std::uintptr_t ScanUnique(const char* patch_name, const char* pattern) {
    std::uintptr_t const first = g_api->scan_pattern("patcher", pattern, 0);
    if (!first) return 0;
    if (g_api->scan_pattern("patcher", pattern, first + 1)) {
        g_api->log("patcher", patch_name);
        g_api->log("patcher", "  ^ signature is not unique on this build, refusing to apply");
        return 0;
    }
    return first;
}

void ApplyBytePatchSigs() {
    const auto& sigs = GetBytePatchSigs();
    for (std::size_t begin = 0; begin < sigs.size();) {
        std::size_t end = begin + 1;
        while (end < sigs.size() && std::string(sigs[end].name) == sigs[begin].name) ++end;

        const char* name = sigs[begin].name;
        if (Enabled(name)) {
            bool applied = false;
            for (std::size_t i = begin; i < end && !applied; ++i) {
                const auto& cand = sigs[i];
                std::uintptr_t const match = ScanUnique(name, cand.pattern);
                if (!match) continue;
                std::uintptr_t const file_offset = RvaToFileOffset(match + cand.site);
                applied = g_api->apply_patch("patcher", name, file_offset,
                                             cand.original.data(), cand.patched.data(),
                                             static_cast<std::uint32_t>(cand.original.size()));
            }
            if (!applied)
                g_api->log("patcher", (std::string(name) +
                           ": no usable signature on this build (unknown version, or already patched)").c_str());
        }
        begin = end;
    }
}

void ApplyValuePatchSigs() {
    const auto& sigs = GetValuePatchSigs();
    for (std::size_t begin = 0; begin < sigs.size();) {
        std::size_t end = begin + 1;
        while (end < sigs.size() && std::string(sigs[end].name) == sigs[begin].name) ++end;

        const auto& first = sigs[begin];
        if (Enabled(first.name)) {
            std::vector<std::uint8_t> computed;
            if (first.is_text) {
                computed = TextValue(first.value_key, OriginalText(first), first.size);
            } else {
                computed = IntToLittleEndianBytes(IntValue(first.value_key, OriginalInt(first)), first.size);
            }

            bool applied = false;
            for (std::size_t i = begin; i < end && !applied; ++i) {
                const auto& cand = sigs[i];
                std::uintptr_t const match = ScanUnique(cand.name, cand.pattern);
                if (!match) continue;
                std::uintptr_t const file_offset = RvaToFileOffset(match + cand.site);
                applied = g_api->apply_patch("patcher", cand.name, file_offset,
                                             cand.original.data(), computed.data(),
                                             static_cast<std::uint32_t>(cand.original.size()));
            }
            if (!applied)
                g_api->log("patcher", (std::string(first.name) +
                           ": no usable signature on this build (unknown version)").c_str());
        }
        begin = end;
    }
}

void ApplyCustomFreePlayText() {
    if (!Enabled(kFreePlayKey)) return;
    std::uintptr_t const match = ScanUnique(kFreePlayKey, kFreePlayPattern);
    if (match) {
        // match+4 push imm8 length; match+6 push imm32 text -> 6 bytes from match+5
        std::string text = TextSetting(kFreePlayValueKey, "FREE PLAY");
        if (text.size() > sizeof(g_free_play_text) - 1) text.resize(sizeof(g_free_play_text) - 1);
        std::memcpy(g_free_play_text, text.c_str(), text.size() + 1);

        std::uint8_t original[6] = {};
        auto const site = reinterpret_cast<const void*>(
            reinterpret_cast<std::uintptr_t>(GetModuleHandleA(nullptr)) + match + 5);
        if (g_api->read_memory(site, original, sizeof(original)) && original[1] == 0x68) {
            std::uint8_t patched[6] = {static_cast<std::uint8_t>(text.size()), 0x68};
            auto const address = static_cast<std::uint32_t>(reinterpret_cast<std::uintptr_t>(g_free_play_text));
            std::memcpy(patched + 2, &address, sizeof(address));
            if (g_api->apply_patch("patcher", kFreePlayKey, RvaToFileOffset(match + 5), original, patched,
                                   sizeof(patched)))
                return;
        }
    }
    g_api->log("patcher", (std::string(kFreePlayKey) +
               ": no usable signature on this build (unknown version, or already patched)").c_str());
}

void ApplyLegacyPatches() {
    std::uint32_t time_date_stamp = 0, entry_point = 0;
    GetCurrentBuildVersion(time_date_stamp, entry_point);
    for (const auto& patch : GetLegacyBytePatches()) {
        if (patch.time_date_stamp != time_date_stamp ||
            patch.address_of_entry_point != entry_point)
            continue;
        if (!Enabled(patch.name))
            continue;
        g_api->apply_patch("patcher", patch.name, patch.file_offset,
                           patch.original.data(), patch.patched.data(),
                           static_cast<std::uint32_t>(patch.original.size()));
    }
}

} // namespace

// Its changes are made once at start: switched at restart only.
extern "C" __declspec(dllexport) int ModRestartToToggle = 1;

extern "C" __declspec(dllexport) void ModOnLoad(const ModAPI* api) {
    g_api = api;
    api->log("patcher", "loaded (signature-based catalog, built " __DATE__ " " __TIME__ ")");
    RegisterAllSettings();
    ApplyBytePatchSigs();
    ApplyValuePatchSigs();
    ApplyCustomFreePlayText();
    ApplyLegacyPatches();
}

BOOL WINAPI DllMain(HINSTANCE, DWORD, LPVOID) {
    return TRUE;
}
