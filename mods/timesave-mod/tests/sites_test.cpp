#include "sites.h"
#include "real_bytes.h"

#include <cstdio>
#include <vector>

static int g_fail = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); ++g_fail; } } while (0)

template <std::size_t N> static std::vector<std::uint8_t> Copy(const std::uint8_t (&a)[N]) {
    return std::vector<std::uint8_t>(a, a + N);
}

int main() {
    using namespace ts::sites;

    // the two waits of the entry attention screen, on both builds
    for (const auto* site : {kAttention4s250, kAttention4s247}) {
        TimerSite t;
        CHECK(ParseTimerSite(site, 26, kAttentionPageMs, t));
        CHECK(t.imm_offset == 12);
        CHECK(t.timer_call == 19);
        CHECK(t.value == 4000);
    }
    for (const auto* site : {kAttention3s250, kAttention3s247}) {
        TimerSite t;
        CHECK(ParseTimerSite(site, 26, kAttentionSecondPageMs, t));
        CHECK(t.value == 3000);
    }

    // wrong duration, too short, other shapes: rejected
    {
        TimerSite t;
        CHECK(!ParseTimerSite(kAttention4s250, 26, kAttentionSecondPageMs, t));
        CHECK(!ParseTimerSite(kAttention4s250, 20, kAttentionPageMs, t));
        auto b = Copy(kAttention4s250);
        b[11] = 0x6A;                                   // push imm8, not imm32
        CHECK(!ParseTimerSite(b.data(), b.size(), kAttentionPageMs, t));
        b = Copy(kAttention4s250);
        b[12] = 0x00;                                   // already patched (0 ms)
        CHECK(!ParseTimerSite(b.data(), b.size(), kAttentionPageMs, t));
    }

    // new duration: little-endian imm32, clamped to what the original wait was
    {
        std::uint8_t out[4] = {};
        EncodeMs(0, 4000, out);
        CHECK(out[0] == 0 && out[1] == 0 && out[2] == 0 && out[3] == 0);
        EncodeMs(500, 4000, out);
        CHECK(out[0] == 0xF4 && out[1] == 0x01 && out[2] == 0 && out[3] == 0);
        EncodeMs(-5, 4000, out);
        CHECK(out[0] == 0 && out[1] == 0);
        EncodeMs(9000, 3000, out);                      // never longer than the game's own wait
        CHECK(out[0] == 0xB8 && out[1] == 0x0B);
    }

    // ticket select screen: decide button, "no ticket" button, list walk,
    // ticket id, browse update - same layout on both builds
    for (int v = 0; v < 2; ++v) {
        const std::uint8_t* decide = v ? kDecide247 : kDecide250;
        const std::uint8_t* none = v ? kNone247 : kNone250;
        const std::uint8_t* walk = v ? kListWalk247 : kListWalk250;
        const std::uint8_t* tid = v ? kTicketId247 : kTicketId250;
        const std::uint8_t* browse = v ? kBrowse247 : kBrowse250;
        DecideSite d;
        CHECK(ParseDecideSite(decide, 70, d));
        CHECK(d.mainline_off == 0x74 && d.list_off == 0x68 && d.cursor_index_off == 0x10);
        CHECK(d.item_off == 0x70 && d.kind_off == 0x6C && d.next_off == 0x14 && d.decided_state == 7);
        CHECK(d.cursor_call == 7 && d.item_call == 20 && d.hook == 12);
        NoneSite n;
        CHECK(ParseNoneSite(none, 31, n));
        CHECK(n.list_off == 0x68 && n.kind_off == 0x6C && n.item_off == 0x70);
        CHECK(n.none_index_call == 10 && n.item_call == 21);
        std::uint32_t stride = 0;
        CHECK(ParseListWalk(walk, 40, stride));
        CHECK(stride == 0x14);
        std::uint32_t id_off = 0;
        CHECK(ParseTicketIdSite(tid, 12, id_off));
        CHECK(id_off == 0x10);
        char pattern[160];
        BrowsePattern(d, pattern, sizeof(pattern));
        CHECK(Match(browse, 28, pattern));
        CHECK(BrowseCursorCall() == 10 && BrowseItemCall() == 23);
    }
    {
        DecideSite d;
        auto b = Copy(kDecide250);
        b[64] = 5;                                       // "decided" state must be the one set by case 0
        CHECK(ParseDecideSite(b.data(), b.size(), d));
        CHECK(d.decided_state == 5);
        b = Copy(kDecide250);
        b[56] = 0x70;                                    // kind and item in the same field: refused
        CHECK(!ParseDecideSite(b.data(), b.size(), d));
        CHECK(!ParseDecideSite(kDecide250, 40, d));
        NoneSite n;
        auto c = Copy(kNone250);
        c[17] = 0x6C;                                    // list read from two different fields
        CHECK(!ParseNoneSite(c.data(), c.size(), n));
        std::uint32_t stride = 0;
        auto w = Copy(kListWalk250);
        w[32] = 0;                                       // zero stride
        CHECK(!ParseListWalk(w.data(), w.size(), stride));
    }

    // result screen state machine layout, read from its tick
    for (const auto* tick : {kResultTick250, kResultTick247}) {
        Machine m;
        CHECK(ParseTick(tick, 42, m));
        CHECK(m.state_off == 0x10 && m.next_off == 0x14 && m.init_slot == 4 && m.terminate_slot == 6);
    }
    {
        Machine m;
        auto t = Copy(kResultTick250);
        t[17] = 0x18;                                    // reads another field than it tests
        CHECK(!ParseTick(t.data(), t.size(), m));
    }

    // result screen: the game's own "no map screen" branch
    for (int v = 0; v < 2; ++v) {
        const std::uint8_t* site = v ? kMapSkipSite247 : kMapSkipSite250;
        const std::uint8_t* target = v ? kMapSkipTarget247 : kMapSkipTarget250;
        MapSkipSite m;
        CHECK(ParseMapSkipSite(site, 24, m));
        CHECK(m.branch == 11 && m.target_rel == 13 + site[12]);
        CHECK(IsMapSkipTarget(target, 13, 0x14));
        CHECK(!IsMapSkipTarget(target, 13, 0x18));      // must write the same next-state field
    }
    {
        MapSkipSite m;                                   // 2.55: the second branch is the one patched
        CHECK(ParseMapSkipSite(kMapSkipSite255, 28, m));
        CHECK(kMapSkipSite255[m.branch] == 0x74 && m.target_rel == 0x916C63 - 0x916BD1);
        CHECK(IsMapSkipTarget(kMapSkipTarget255, 13, 0x14));
    }
    {
        MapSkipSite m;
        auto s = Copy(kMapSkipSite250);
        s[11] = 0xEB;                                    // already patched
        CHECK(!ParseMapSkipSite(s.data(), s.size(), m));
        auto t = Copy(kMapSkipTarget250);
        t[5] = 0x89;                                     // not `mov dword [esi+x], imm32`
        CHECK(!IsMapSkipTarget(t.data(), t.size(), 0x14));
    }

    // map progress screen: button update, skip press, skip handler - offsets differ per build
    for (int v = 0; v < 2; ++v) {
        const std::uint8_t* upd = v ? kMapUpdate247 : kMapUpdate250;
        const std::uint8_t* get = v ? kStepGetter247 : kStepGetter250;
        const std::uint8_t* press = v ? kMapPress247 : kMapPress250;
        const std::uint8_t* hnd = v ? kMapSkipHandler247 : kMapSkipHandler250;
        const std::uint32_t enabled = v ? 0x474 : 0x478;
        MapUpdateSite u;
        CHECK(ParseMapUpdateSite(upd, 63, u));
        CHECK(u.outer_off == 0x1E8 && u.steps_off == 0x274 && u.enabled_off == enabled && u.hook == 56);
        CHECK(upd[u.hook] == 0x80 && upd[u.outer_get_call] == 0xE8 && upd[u.steps_get_call] == 0xE8);
        std::uint32_t cur = 0;
        CHECK(ParseStepGetter(get, 4, cur));
        CHECK(cur == 0x1C);
        CHECK(ParseMapPressSite(press, 33));
        CHECK(press[kMapPressCall] == 0xE8);
        MapSkipHandler h;
        CHECK(ParseMapSkipHandler(hnd, 77, h));
        CHECK(h.enabled_off == enabled && h.pressed_off == enabled + 1);
        CHECK(h.debounce_off == (v ? 0x408u : 0x40Cu) && hnd[h.reset_call] == 0xE8);
    }
    {
        MapUpdateSite u;
        auto b = Copy(kMapUpdate250);
        b[24] = 0xE8; b[25] = 0x01;                      // both sequencers at the same place
        CHECK(!ParseMapUpdateSite(b.data(), b.size(), u));
        CHECK(!ParseMapUpdateSite(kMapUpdate250, 40, u));
        MapSkipHandler h;
        auto c = Copy(kMapSkipHandler250);
        c[62] = 0x7B;                                    // tests one flag, sets another
        CHECK(!ParseMapSkipHandler(c.data(), c.size(), h));
        auto p = Copy(kMapPress250);
        p[29] ^= 1;                                      // pushes another button id than it compared
        CHECK(!ParseMapPressSite(p.data(), p.size()));
        std::uint32_t cur = 0;
        const std::uint8_t wide[] = {0x8B, 0x81, 0x1C, 0xC3};
        CHECK(!ParseStepGetter(wide, 4, cur));
    }

    // attract intro: the page wait, and its file offset for apply_patch
    {
        struct { const std::uint8_t* site; const std::uint8_t* headers; std::uint32_t rva, file; } real[] = {
            {kIntroWait250, kHeaders250, 0x893D0E, 0x89310E},
            {kIntroWait247, kHeaders247, 0x86F69E, 0x86EA9E},
        };
        for (const auto& r : real) {
            CHECK(ParseIntroWaitSite(r.site, kIntroWaitLength));
            CHECK(r.site[kIntroWaitPush] == 0xFF && r.site[kIntroWaitPush + kIntroWaitPushLength] == 0x8D);
            std::uint32_t off = 0;
            CHECK(RvaToFileOffset(r.headers, 0x400, r.rva, off));
            CHECK(off == r.file);
            auto done = std::vector<std::uint8_t>(r.site, r.site + kIntroWaitLength);
            for (std::size_t i = 0; i < kIntroWaitPushLength; ++i) done[kIntroWaitPush + i] = kIntroWaitPatched[i];
            CHECK(!ParseIntroWaitSite(done.data(), done.size()));   // never patched twice
        }
        std::uint32_t off = 0;
        CHECK(!RvaToFileOffset(kHeaders250, 0x30, 0x1000, off));
        CHECK(!RvaToFileOffset(kHeaders250, 0x400, 0x7FFFFFFF, off));
    }

    // picking the list index of a ticket id
    {
        const std::uint32_t ids[] = {110, 2070, 5510, 0};
        CHECK(FindTicket(ids, 4, 2070) == 1);
        CHECK(FindTicket(ids, 4, 5510) == 2);
        CHECK(FindTicket(ids, 4, 999) == -1);
        CHECK(FindTicket(ids, 0, 110) == -1);
    }

    std::printf(g_fail ?"%d FAILED\n" : "all passed\n", g_fail);
    return g_fail ? 1 : 0;
}
