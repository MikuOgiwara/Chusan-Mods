#include "trigger.h"

#include "credit.h"
#include "env.h"
#include "logic.h"

#include <chusan/aime.h>

#include <windows.h>

namespace fm::trigger {

namespace {

constexpr DWORD kRetryMs = 500;  // reader busy: try again later

int g_end_key = VK_F7;  // `end_key` setting, a virtual-key code; 0 = no key
logic::CardScan g_card;
bool g_card_unavailable_logged = false;

bool GameHasFocus() {
    DWORD pid = 0;
    GetWindowThreadProcessId(GetForegroundWindow(), &pid);
    return pid == GetCurrentProcessId();
}

// Render thread: only raises the request, the tick does the work.
void OnFrame(void*, void*) {
    static bool was_down = false;
    const bool down = g_end_key != 0 && GameHasFocus() && (GetAsyncKeyState(g_end_key) & 0x8000) != 0;
    if (down && !was_down) {
        Log("key %d: end-credit requested", g_end_key);
        credit::RequestExit();
    }
    was_down = down;
}

// Game thread, every Play tick. Same sequence as the login screen (and
// quick_retry): start a scan, then only watch the login flag each frame.
// Scans only while armed, i.e. at song select; quick_retry scans only during
// a track, so the reader is never shared.
void OnGameTick(bool armed) {
    switch (logic::NextCardAction(g_card, armed, GetTickCount(), kRetryMs)) {
        case logic::CardAction::None:
            return;
        case logic::CardAction::Start: {
            if (!chusan::aime::available(api)) {
                if (!g_card_unavailable_logged) Log("card reader not available on this build - key only");
                g_card_unavailable_logged = true;
                logic::CardStarted(g_card, false, GetTickCount());
                return;
            }
            const bool ok = chusan::aime::start_scan(api);
            logic::CardStarted(g_card, ok, GetTickCount());
            if (ok) Log("card reader: waiting for a card at song select");
            return;
        }
        case logic::CardAction::Poll:
            if (!chusan::aime::card_detected_like_login(api)) return;
            chusan::aime::stop_scan(api);
            logic::CardStopped(g_card);
            Log("card: end-credit requested");
            credit::RequestExit();
            return;
        case logic::CardAction::Stop:
            chusan::aime::stop_scan(api);
            logic::CardStopped(g_card);
            Log("card reader released (left song select)");
            return;
    }
}

} // namespace

bool Install() {
    credit::SetTickListener(&OnGameTick);
    g_end_key = api->get_config_int(kModName, "end_key", VK_F7);
    if (!api->on_frame(&OnFrame, nullptr)) Log("on_frame unavailable - end key inactive");
    Log("present a card (or press key %d) at song select to end the credit", g_end_key);
    return true;
}

} // namespace fm::trigger
