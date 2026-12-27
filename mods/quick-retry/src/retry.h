// The retry itself: guards, deferral to a game thread, and the three
// candidate strategies.
//
// A request never executes where it is made. The key is polled on the render
// thread (on_frame), but the state machine belongs to a game thread, so a
// request is parked and consumed by the first state-machine hook that fires -
// inside a genuine call frame of the machine we are about to drive.
//
// ExecSite::Auto falls back to the render thread after fallback_frames when no
// game-thread hook fires, so the feature still does something visible on a
// build where those slots only tick on transitions. The log always names the
// site that ran it.

#pragma once

enum class Screen : int;
struct ModAPI;

namespace qr::retry {

// Strategy id for "end the track now and go to the result screen".
constexpr int kQuickDeath = 10;
// Strategy id for "cancel the track and go back to song select".
constexpr int kReselect = 11;

// Locates the fast-retry patch site. Call once, after the config is loaded.
void init(const ModAPI* api);

// Called from the input poll. Applies the thread-independent guards
// (enabled, cooldown, current screen) and parks the request.
void request(int strategy, const char* source);

void on_screen(Screen screen);

// Render thread, once per frame: drives the Auto fallback.
void on_frame_tick();

// Game thread, from any state-machine hook.
void run_pending(const char* site_class, unsigned site_slot);

// Game thread, at the entry of PlayMusic's init dispatcher, before it reads
// the state it is about to enter.
void on_music_init(void* instance);

} // namespace qr::retry
