#pragma once

// Game code shapes read by resulthold, as pure byte checks so they are
// unit-tested against the real bytes of every supported build
// (tests/real_bytes.h). Nothing version-specific is stored.

#include <chusan/code.h>

#include <cstddef>
#include <cstdint>

namespace rh::sites {

// projView::PlayMusicResultScoreObject::Impl, the update that runs the score
// screen's steps (edi = its step sequencer). When the last counting step is
// over the screen enters its wait step, with a timeout:
//   push 6; mov ecx,edi; call setStep
//   push 15000; mov ecx,edi; call setWait          <- the imm32 is the timeout, in ms
// The same pair exists a second time, for a player who skipped the counting:
//   push 6; mov ecx,edi; mov byte [esi+skipped],0; call setStep
//   push 15000; mov ecx,edi; call setWait
constexpr std::uint32_t kGameTimeoutMs = 15000;

struct TimeoutSite {
    const char* pattern;
    std::size_t length;
    std::size_t imm;  // offset of the timeout's imm32 in the match
};

constexpr TimeoutSite kTimeoutSites[2] = {
    {"6A 06 8B CF E8 ?? ?? ?? ?? 68 98 3A 00 00 8B CF E8", 17, 10},
    {"6A 06 8B CF C6 86 ?? ?? ?? ?? 00 E8 ?? ?? ?? ?? 68 98 3A 00 00 8B CF E8", 24, 17},
};

inline bool CheckTimeoutSite(const TimeoutSite& s, const std::uint8_t* c, std::size_t n) {
    return n >= s.length && chusan::code::match(c, n, s.pattern) && c[s.imm - 1] == 0x68 &&
           chusan::code::u32(c + s.imm) == kGameTimeoutMs;
}

// The timeout to write for a setting in seconds: 0 = "no limit" (a day),
// anything below the game's own 15 s is left at 15 s, capped at a day.
constexpr std::uint32_t kDayMs = 24u * 60u * 60u * 1000u;

inline std::uint32_t TimeoutFor(int seconds) {
    if (seconds <= 0) return kDayMs;
    const std::uint64_t ms = static_cast<std::uint64_t>(seconds) * 1000u;
    if (ms < kGameTimeoutMs) return kGameTimeoutMs;
    return ms > kDayMs ? kDayMs : static_cast<std::uint32_t>(ms);
}

}  // namespace rh::sites
