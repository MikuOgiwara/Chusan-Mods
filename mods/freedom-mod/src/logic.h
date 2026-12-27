#pragma once

#include <cstdint>

namespace fm::logic {

constexpr int kResult = 12;       // Play: PlayMusicResult
constexpr int kTotalResult = 13;  // Play: PlayTotalResult (credit end)

struct Tracker {
    int last_state = -1;
    int played = 0;
};

// The initFunc dispatcher can run more than once for the same state, so only
// a real state change counts.
inline bool OnState(Tracker& t, int state) {
    if (state == t.last_state) return false;
    t.last_state = state;
    if (state == kResult) ++t.played;
    return true;
}

// A credit boundary is a login/logout, not a Play state.
inline void NewCredit(Tracker& t) {
    t.last_state = -1;
    t.played = 0;
}

enum class Exit { Ok, NotAtSelect, NoTrackPlayed };

inline Exit CanExit(bool at_select, int played) {
    if (!at_select) return Exit::NotAtSelect;
    if (played < 1) return Exit::NoTrackPlayed;
    return Exit::Ok;
}

inline const char* Why(Exit e) {
    switch (e) {
        case Exit::Ok: return "ok";
        case Exit::NotAtSelect: return "not at song select";
        case Exit::NoTrackPlayed: return "no track played in this credit";
    }
    return "?";
}

// Tracks of a credit in freedom mode: the most the game's track counter is
// made for (two digits). Not a setting.
constexpr int kTracks = 99;

// "At song select" = the song list's own per-frame poll ran a moment ago.
inline bool ListAlive(std::uint32_t last_poll, std::uint32_t now, std::uint32_t window) {
    return last_poll != 0 && static_cast<std::uint32_t>(now - last_poll) <= window;
}

// The exit replays what a player's confirm does, in the game's own order:
//   Deciding   the song list is told a song was decided        (list poll)
//   Closing    the game closes the list and opens the sub-menu
//   Confirming the sub-menu is told "start" (its answer)        (sub-menu poll)
// after which the game runs its own ending and Play asks for its next state.
enum class Phase { Idle, Deciding, Closing, Confirming };

struct ExitFlow {
    Phase phase = Phase::Idle;
    std::uint32_t started = 0;
    std::uint32_t closing_since = 0;
};

inline bool Begin(ExitFlow& f, std::uint32_t now) {
    if (f.phase != Phase::Idle) return false;
    f.phase = Phase::Deciding;
    f.started = now;
    return true;
}

// true = the caller must mark the song list decided now.
inline bool OnListPoll(ExitFlow& f, std::uint32_t now) {
    if (f.phase != Phase::Deciding) return false;
    f.phase = Phase::Closing;
    f.closing_since = now;
    return true;
}

// true = the caller must give the sub-menu its "start" answer now.
inline bool OnSubMenuPoll(ExitFlow& f, std::uint32_t now, std::uint32_t settle) {
    if (f.phase != Phase::Closing) return false;
    if (static_cast<std::uint32_t>(now - f.closing_since) < settle) return false;
    f.phase = Phase::Confirming;
    return true;
}

inline bool TimedOut(const ExitFlow& f, std::uint32_t now, std::uint32_t limit) {
    return f.phase != Phase::Idle && static_cast<std::uint32_t>(now - f.started) >= limit;
}

inline void Finish(ExitFlow& f) { f = ExitFlow{}; }

// Sessions at any point of a freedom credit: a dan (course) or an online
// battle. The game allows them only as the first play of a credit, indexes
// their tracks by the credit's played count, and ends the credit when they are
// over. So: played is set to 0 when Play enters the session's first state in
// the session's mode, and when the game asks for the credit end from a session
// result the request becomes "next play" (state 0) with played = saved +
// session tracks and the mode back to normal.
struct SessionMode {
    int mode;   // credit play mode
    int state;  // Play state that starts it (course select, battle)
};

struct Dan {
    bool active = false;
    int mode = 0;
    int saved = 0;
};

struct DanStep {
    bool write_played = false;
    int played = 0;
};

inline DanStep OnDanState(Dan& d, int state, int mode, int played, const SessionMode* modes, int count) {
    DanStep s;
    if (!d.active) {
        for (int i = 0; i < count; ++i) {
            if (modes[i].state != state || modes[i].mode != mode) continue;
            d.active = true;
            d.mode = mode;
            d.saved = played;
            s.write_played = true;
            s.played = 0;
            break;
        }
        return s;
    }
    if (mode != d.mode) {  // session left before it started, back to a normal play
        d.active = false;
        s.write_played = true;
        s.played = d.saved + played;
    }
    return s;
}

struct DanEnd {
    bool redirect = false;
    int next = 0;
    int played = 0;
    bool set_normal = false;
};

inline DanEnd OnDanEndRequest(Dan& d, int state, int next, int played, int max_tracks) {
    DanEnd e;
    if (!d.active || state != kResult || next <= 0) return e;
    d.active = false;
    const int total = d.saved + played;
    if (total >= max_tracks) return e;
    e.redirect = true;
    e.next = 0;
    e.played = total;
    e.set_normal = true;
    return e;
}

// Card trigger. The reader is scanned only while an exit would be accepted,
// i.e. at song select; quick_retry scans it only during a track, so the two
// never hold the reader at the same time.
inline bool CardArmed(bool at_select, int played, Phase phase) {
    return at_select && played >= 1 && phase == Phase::Idle;
}

enum class CardAction { None, Start, Poll, Stop };

struct CardScan {
    bool active = false;
    bool failed = false;           // last start refused (reader busy)
    std::uint32_t last_try = 0;
};

inline CardAction NextCardAction(const CardScan& c, bool armed, std::uint32_t now, std::uint32_t retry) {
    if (c.active) return armed ? CardAction::Poll : CardAction::Stop;
    if (!armed) return CardAction::None;
    if (c.failed && static_cast<std::uint32_t>(now - c.last_try) < retry) return CardAction::None;
    return CardAction::Start;
}

inline void CardStarted(CardScan& c, bool ok, std::uint32_t now) {
    c.active = ok;
    c.failed = !ok;
    c.last_try = now;
}

inline void CardStopped(CardScan& c) {
    c.active = false;
    c.failed = false;
}

} // namespace fm::logic
