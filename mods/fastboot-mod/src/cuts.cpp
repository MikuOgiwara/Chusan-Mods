#include "cuts.h"

#include "sites.h"

#include <cstdint>
#include <cstdio>

namespace fb::cuts {

namespace {

constexpr const char* kModName = "fastboot_mod";
constexpr std::size_t kHeaderBytes = 0x1000;
constexpr std::size_t kMaxSite = 64;

void Log(const ModAPI* api, const char* what, const char* why) {
    char msg[200];
    std::snprintf(msg, sizeof(msg), "%s: %s", what, why);
    api->log(kModName, msg);
}

bool ApplyOne(const ModAPI* api, const sites::Cut& cut, const std::uint8_t* headers) {
    const std::uintptr_t rva = api->scan_pattern(kModName, cut.pattern, 0);
    if (!rva) {
        Log(api, cut.name, "not found on this build (or already patched) - left as is");
        return false;
    }
    if (api->scan_pattern(kModName, cut.pattern, rva + 1)) {
        Log(api, cut.name, "signature is ambiguous - left as is");
        return false;
    }
    std::uint8_t code[kMaxSite] = {};
    const std::size_t n = sites::PatternLength(cut.pattern);
    std::uint32_t file_offset = 0;
    if (n > kMaxSite || !api->read_memory(reinterpret_cast<const void*>(api->get_module_base() + rva), code,
                                          static_cast<std::uint32_t>(n)) ||
        !sites::CheckCut(cut, code, n) ||
        !sites::RvaToFileOffset(headers, kHeaderBytes, static_cast<std::uint32_t>(rva + cut.offset), file_offset)) {
        Log(api, cut.name, "unexpected code - left as is");
        return false;
    }
    return api->apply_patch(kModName, cut.name, file_offset, cut.original, cut.patched,
                            static_cast<std::uint32_t>(cut.length));
}

}  // namespace

int Apply(const ModAPI* api) {
    static std::uint8_t headers[kHeaderBytes];
    const bool have_headers =
        api->read_memory(reinterpret_cast<const void*>(api->get_module_base()), headers, sizeof(headers));
    int applied = 0;
    for (const sites::Cut& cut : sites::kCuts) {
        // read for every cut, so each key is written to the config with its default
        const bool enabled = api->get_config_int(kModName, cut.group, 1) != 0;
        if (!enabled) {
            Log(api, cut.name, "off in the config");
            continue;
        }
        if (!have_headers) {
            Log(api, cut.name, "could not read the module headers - left as is");
            continue;
        }
        if (ApplyOne(api, cut, headers)) ++applied;
    }
    return applied;
}

}  // namespace fb::cuts
