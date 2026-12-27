#include "logic.h"

#include <cstdio>

static int g_fail = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); ++g_fail; } } while (0)

int main() {
    using namespace fm::logic;

    Tracker t;
    CHECK(OnState(t, 0));
    CHECK(t.played == 0);
    CHECK(!OnState(t, 0));                       // repeated dispatch of the same state
    OnState(t, 6);
    OnState(t, 11);                              // PlayMusic
    CHECK(t.played == 0);
    OnState(t, kResult);
    CHECK(t.played == 1);
    CHECK(!OnState(t, kResult));                 // repeated dispatch: no double count
    CHECK(t.played == 1);
    // Play loops through state 0 before every track of the SAME credit
    // (seen live: 12 -> 0 -> 1 -> 2 -> 4 -> 5 -> 6): must not reset the count.
    OnState(t, 0);
    OnState(t, 6);
    CHECK(t.played == 1);
    CHECK(CanExit(true, t.played) == Exit::Ok);
    OnState(t, 11);
    OnState(t, kResult);
    CHECK(t.played == 2);
    NewCredit(t);                                // login / logout
    CHECK(t.played == 0);
    CHECK(t.last_state == -1);
    OnState(t, kResult);                         // first state seen counts again
    CHECK(t.played == 1);

    CHECK(CanExit(true, 1) == Exit::Ok);
    CHECK(CanExit(true, 5) == Exit::Ok);
    CHECK(CanExit(true, 0) == Exit::NoTrackPlayed);
    CHECK(CanExit(false, 3) == Exit::NotAtSelect);   // during a track, menus, results...
    CHECK(CanExit(false, 0) == Exit::NotAtSelect);   // not-at-select wins over no-track

    // The song list is "alive" only if its own poll ran recently.
    CHECK(ListAlive(1000, 1100, 250));
    CHECK(!ListAlive(1000, 1400, 250));
    CHECK(!ListAlive(0, 5000, 250));                 // never polled
    CHECK(ListAlive(4000000000u, 4000000100u, 250));
    CHECK(ListAlive(4294967200u, 100u, 250));        // GetTickCount wrap-around

    // Exit phases driven by the game's own polls.
    ExitFlow f;
    CHECK(f.phase == Phase::Idle);
    CHECK(!OnListPoll(f, 100));                      // nothing requested: leave the list alone
    CHECK(!OnSubMenuPoll(f, 100, 600));
    CHECK(Begin(f, 1000));
    CHECK(!Begin(f, 1001));                          // already ending
    CHECK(!OnSubMenuPoll(f, 1010, 600));             // list not decided yet
    CHECK(OnListPoll(f, 1016));                      // -> mark the list decided, once
    CHECK(!OnListPoll(f, 1032));
    CHECK(f.phase == Phase::Closing);
    CHECK(!OnSubMenuPoll(f, 1300, 600));             // settle time not over
    CHECK(OnSubMenuPoll(f, 1616, 600));              // -> inject the sub-menu answer, once
    CHECK(!OnSubMenuPoll(f, 1632, 600));
    CHECK(f.phase == Phase::Confirming);
    CHECK(!TimedOut(f, 5000, 8000));
    CHECK(TimedOut(f, 9000, 8000));
    CHECK(TimedOut(f, 9000, 8000));
    Finish(f);
    CHECK(f.phase == Phase::Idle);
    CHECK(!TimedOut(f, 99999, 8000));                // nothing in progress
    CHECK(Begin(f, 50000));                          // usable again
    ExitFlow w;
    Begin(w, 4294967000u);
    CHECK(!TimedOut(w, 4294967200u, 8000));
    CHECK(TimedOut(w, 8000u, 8000));                 // wrapped clock, 8.3 s later

    CHECK(kTracks == 99);

    // Card reader: only scans while armed (at song select, exit allowed)
    {
        CardScan c;
        CHECK(NextCardAction(c, false, 1000, 500) == CardAction::None);
        CHECK(NextCardAction(c, true, 1000, 500) == CardAction::Start);
        CardStarted(c, false, 1000);                         // reader busy
        CHECK(NextCardAction(c, true, 1200, 500) == CardAction::None);   // wait before retrying
        CHECK(NextCardAction(c, true, 1500, 500) == CardAction::Start);
        CardStarted(c, true, 1500);
        CHECK(c.active);
        CHECK(NextCardAction(c, true, 1516, 500) == CardAction::Poll);
        CHECK(NextCardAction(c, false, 1532, 500) == CardAction::Stop);  // left song select
        CardStopped(c);
        CHECK(!c.active);
        CHECK(NextCardAction(c, false, 1548, 500) == CardAction::None);
        CHECK(NextCardAction(c, true, 1564, 500) == CardAction::Start);  // back: no retry delay after a stop
        CardStarted(c, true, 1564);
        CardStopped(c);                                      // card seen -> stopped by the caller
        CHECK(NextCardAction(c, true, 1580, 500) == CardAction::Start);
    }
    CHECK(CardArmed(true, 1, Phase::Idle));
    CHECK(!CardArmed(false, 1, Phase::Idle));                // not at song select (e.g. in a track)
    CHECK(!CardArmed(true, 0, Phase::Idle));                 // no track played yet
    CHECK(!CardArmed(true, 2, Phase::Deciding));             // already ending

    // Sessions (dan = course, online battle): the game indexes their tracks by
    // the credit's played count, so it is 0 during the session and put back after.
    {
        const SessionMode modes[] = {{1, 3}, {2, 10}};    // {mode, Play state that starts it}
        const int kCourse = 1, kBattle = 2, kNormal = 0;
        {
            Dan d;
            DanStep s = OnDanState(d, 3, kCourse, 2, modes, 2);   // course select after 2 tracks
            CHECK(s.write_played && s.played == 0);
            CHECK(d.active && d.saved == 2 && d.mode == kCourse);
            CHECK(!OnDanState(d, 7, kCourse, 0, modes, 2).write_played);
            CHECK(!OnDanState(d, 11, kCourse, 0, modes, 2).write_played);
            CHECK(!OnDanState(d, 12, kCourse, 1, modes, 2).write_played);
            DanEnd e = OnDanEndRequest(d, 12, 13, 3, 99);         // course over: credit end asked
            CHECK(e.redirect && e.next == 0 && e.played == 5 && e.set_normal);
            CHECK(!d.active);
            CHECK(!OnDanEndRequest(d, 12, 13, 5, 99).redirect);   // nothing running: real credit end
        }
        {
            Dan d;
            DanStep s = OnDanState(d, 10, kBattle, 3, modes, 2);  // online battle after 3 tracks
            CHECK(s.write_played && s.played == 0 && d.mode == kBattle);
            CHECK(!OnDanState(d, 11, kBattle, 0, modes, 2).write_played);
            CHECK(!OnDanState(d, 10, kBattle, 1, modes, 2).write_played);  // next battle round: untouched
            CHECK(!OnDanEndRequest(d, 12, 0, 1, 99).redirect);    // round 1 -> round 2
            DanEnd e = OnDanEndRequest(d, 12, 13, 4, 99);         // 4 rounds: credit end asked
            CHECK(e.redirect && e.played == 7);
        }
        {
            Dan d;
            OnDanState(d, 3, kCourse, 4, modes, 2);
            CHECK(!OnDanEndRequest(d, 11, 13, 1, 99).redirect);   // only from the result screen
            DanEnd e = OnDanEndRequest(d, 12, 16, 2, 99);         // course failed -> game over asked
            CHECK(e.redirect && e.played == 6);
        }
        {
            Dan d;
            OnDanState(d, 3, kCourse, 98, modes, 2);
            CHECK(!OnDanEndRequest(d, 12, 13, 3, 99).redirect);   // 98 + 3 >= 99: really over
            CHECK(!d.active);
        }
        {
            Dan d;
            OnDanState(d, 3, kCourse, 1, modes, 2);
            DanStep s = OnDanState(d, 2, kNormal, 0, modes, 2);   // course select left, normal play
            CHECK(s.write_played && s.played == 1);
            CHECK(!d.active);
        }
        {
            Dan d;
            CHECK(!OnDanState(d, 3, kNormal, 2, modes, 2).write_played);   // state without its mode
            CHECK(!OnDanState(d, 10, kCourse, 2, modes, 2).write_played);  // wrong mode for the state
            CHECK(!OnDanState(d, 6, kCourse, 0, modes, 2).write_played);
            CHECK(!d.active);
        }
    }

    std::printf(g_fail ?"%d FAILED\n" : "all passed\n", g_fail);
    return g_fail ? 1 : 0;
}
