#include <chusan/code.h>
#include <chusan/scene.h>

#include <algorithm>
#include <cstdint>

namespace {

constexpr const char* kModName = "score_countdown";

// The HUD update's "points lost" display branch computes max - loss():
//   +0x33 call tracker(playData)   +0x3A call loss(tracker)   +0x3F mov ecx,max
constexpr const char* kLossBranchPattern =
    "8B ?? D0 01 00 00 83 ?? 02 75 ?? 8B ?? E8 ?? ?? ?? ?? 8B C8 E8 ?? ?? ?? ?? 8B ?? 68 50 E8 ?? ?? ?? ?? "
    "BB 50 69 0F 00";
constexpr std::size_t kTrackerCall = 0x33;
constexpr std::size_t kLossCall = 0x3A;
constexpr std::size_t kMaxImm = 0x40;

// The score board refresh: tracker(playData) -> score(tracker) -> setScore(this, score).
constexpr const char* kBoardRefreshPattern =
    "8B CE E8 ?? ?? ?? ?? 8B C8 E8 ?? ?? ?? ?? 50 8B CF E8 ?? ?? ?? ?? 8B CE E8 ?? ?? ?? ?? 8B C8 E8 ?? ?? ?? ?? "
    "50 8B CF E8";
constexpr std::size_t kBoardSetCall = 17;
constexpr std::size_t kBoardSetReturn = 22;

const ModAPI* g_api = nullptr;
std::uintptr_t g_board_return = 0;
std::uint32_t g_tracker_off = 0, g_loss_off = 0;
std::int32_t g_max = 0;
// Off outside play: unjudged notes of a quit track never reach the loss counter,
// so the result screen would keep showing the maximum instead of the real score.
bool InTrack() { return chusan::scene::current() == chusan::scene::Scene::Track; }

// lea eax,[ecx+d8] ; ret
bool ParseTracker(const std::uint8_t* b, std::uint32_t& off) {
    if (b[0] != 0x8D || b[1] != 0x41 || b[3] != 0xC3) return false;
    off = b[2];
    return true;
}

// mov eax,[ecx+d32] ; ret
bool ParseGetter(const std::uint8_t* b, std::uint32_t& off) {
    if (b[0] != 0x8B || b[1] != 0x81 || b[6] != 0xC3) return false;
    off = chusan::code::u32(b + 2);
    return true;
}

// Entry of setScore(this, score); esi = the play data of the board refresh.
void OnBoardScore(RegisterContext& ctx, void*) {
    std::uint32_t ret = 0;
    std::int32_t loss = 0;
    if (!InTrack()) return;
    if (!chusan::code::read(g_api, ctx.esp, &ret, 4) || ret != g_board_return) return;
    if (!chusan::code::read(g_api, ctx.esi + g_tracker_off + g_loss_off, &loss, 4)) return;
    chusan::code::write<std::int32_t>(g_api, ctx.esp + 4, std::max(0, g_max - loss));
}

}  // namespace

extern "C" __declspec(dllexport) void ModOnLoad(const ModAPI* api) {
    g_api = api;
    if (!api->get_config_int(kModName, "enabled", 1)) return;

    const std::uintptr_t branch = chusan::code::scan_unique(api, kModName, kLossBranchPattern);
    const std::uintptr_t board = chusan::code::scan_unique(api, kModName, kBoardRefreshPattern);
    const std::uintptr_t tracker_fn = branch ? chusan::code::call_target(api, branch + kTrackerCall) : 0;
    const std::uintptr_t loss_fn = branch ? chusan::code::call_target(api, branch + kLossCall) : 0;
    const std::uintptr_t set_fn = board ? chusan::code::call_target(api, board + kBoardSetCall) : 0;

    std::uint8_t tracker[4] = {}, loss[7] = {};
    if (!set_fn || !chusan::code::read(api, tracker_fn, tracker, sizeof(tracker)) || !ParseTracker(tracker, g_tracker_off) ||
        !chusan::code::read(api, loss_fn, loss, sizeof(loss)) || !ParseGetter(loss, g_loss_off) ||
        !chusan::code::read(api, branch + kMaxImm, &g_max, 4) || g_max <= 0) {
        api->log(kModName, "score board or loss counter not recognised, off");
        return;
    }
    if (!chusan::scene::follow(api, kModName, nullptr, nullptr)) {
        api->log(kModName, "the play screen cannot be followed, off");
        return;
    }
    g_board_return = board + kBoardSetReturn;
    if (!api->install_mid_hook(kModName, set_fn - api->get_module_base(), &OnBoardScore, nullptr)) {
        api->log(kModName, "hook could not be installed");
        return;
    }
    api->log(kModName, "on: the score board counts down from the maximum");
}
