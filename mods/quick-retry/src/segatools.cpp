#include "segatools.h"

#include <windows.h>

#include "log.h"

namespace qr::segatools {

namespace {

// segatools: SEGATOOLS_CONFIG_PATH if set, else .\segatools.ini (relative to
// the working directory, which start.bat sets to the game's bin folder).
bool locate_ini(char* out, DWORD size) {
    const DWORD n = GetEnvironmentVariableA("SEGATOOLS_CONFIG_PATH", out, size);
    if (n > 0 && n < size && GetFileAttributesA(out) != INVALID_FILE_ATTRIBUTES) return true;

    if (GetFullPathNameA(".\\segatools.ini", size, out, nullptr) > 0 &&
        GetFileAttributesA(out) != INVALID_FILE_ATTRIBUTES) {
        return true;
    }
    return false;
}

// A custom aimeio DLL replaces the keyboard emulation entirely. segatools looks
// at [aimeio] path, then SEGATOOLS_AIMEIO_PATH, then SEGATOOLS_IO_ROOT\aimeio.dll.
bool custom_aimeio_present(const char* ini) {
    char value[MAX_PATH] = {};
    GetPrivateProfileStringA("aimeio", "path", "", value, sizeof(value), ini);
    if (value[0] != '\0') return true;

    if (GetEnvironmentVariableA("SEGATOOLS_AIMEIO_PATH", value, sizeof(value)) > 0) return true;

    char root[MAX_PATH] = {};
    const DWORD n = GetEnvironmentVariableA("SEGATOOLS_IO_ROOT", root, sizeof(root));
    if (n > 0 && n < sizeof(root) - 12) {
        lstrcatA(root, "\\aimeio.dll");
        if (GetFileAttributesA(root) != INVALID_FILE_ATTRIBUTES) return true;
    }
    return false;
}

} // namespace

CardKey find_card_key() {
    CardKey key{false, false, 0, ""};

    char ini[MAX_PATH] = {};
    if (!locate_ini(ini, sizeof(ini))) {
        key.reason = "no segatools.ini - real cabinet or other loader, no card key";
        return key;
    }
    key.ini_found = true;

    if (GetPrivateProfileIntA("aime", "enable", 1, ini) == 0) {
        key.reason = "[aime] enable=0 - a real reader is in use, no card key";
        return key;
    }
    if (custom_aimeio_present(ini)) {
        key.reason = "custom aimeio DLL - the reader is not keyboard-driven, no card key";
        return key;
    }

    key.emulated = true;
    key.vk = GetPrivateProfileIntA("aime", "scan", VK_RETURN, ini);
    key.reason = "segatools keyboard emulation";
    logf("segatools: %s ([aime] scan=0x%02X) from %s", key.reason, key.vk, ini);
    return key;
}

} // namespace qr::segatools
