#include <cstdio>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>
#include <windows.h>

#include "../src/patch_table.h"

namespace {

int CountPatternBytes(const char* pattern) {
    int n = 0;
    const char* p = pattern;
    while (*p) {
        while (*p == ' ') ++p;
        if (!*p) break;
        char tok[3] = {p[0], p[1] ? p[1] : ' ', 0};
        bool ok = (tok[1] == ' ') ||
                  (std::strcmp(tok, "??") == 0) ||
                  (std::isxdigit(tok[0]) && std::isxdigit(tok[1]));
        if (!ok) return -1;
        ++n;
        p += 2;
        if (*p && *p != ' ') return -1;
    }
    return n;
}

int CountCandidates(const std::vector<BytePatchSig>& sigs, const char* name) {
    int n = 0;
    for (const auto& s : sigs)
        if (std::string(s.name) == name) ++n;
    return n;
}

int CountValueCandidates(const std::vector<ValuePatchSig>& sigs, const char* name) {
    int n = 0;
    for (const auto& s : sigs)
        if (std::string(s.name) == name) ++n;
    return n;
}

} // namespace

int main() {
    int failures = 0;

    // Catalog shape: 13 signature-located byte patches (no_encryption_1/2
    // each carry 2 original-byte variants) + 1 legacy offset patch.
    {
        const auto& sigs = GetBytePatchSigs();
        int names = 0;
        for (std::size_t i = 0; i < sigs.size(); ++i)
            if (i == 0 || std::string(sigs[i].name) != sigs[i - 1].name) ++names;

        if (names != 13) {
            printf("FAIL: %d distinct byte-patch names, expected 13\n", names);
            failures++;
        } else if (CountCandidates(sigs, "no_encryption_1") != 3 ||
                   CountCandidates(sigs, "no_encryption_2") != 3) {
            printf("FAIL: no_encryption_* should have 3 candidates each (0xfa, 0xf5, 0xff variants)\n");
            failures++;
        } else if (CountCandidates(sigs, "bypass_appuser_check") != 0) {
            printf("FAIL: bypass_appuser_check must stay legacy-only (un-signable)\n");
            failures++;
        } else {
            printf("PASS: byte-patch catalog has 13 names with expected candidate counts\n");
        }
    }

    // Every pattern must parse, and the site + patch length must fit inside it.
    {
        int bad = 0;
        for (const auto& s : GetBytePatchSigs()) {
            int n = CountPatternBytes(s.pattern);
            if (n < 0 || s.site + s.original.size() > static_cast<std::uint32_t>(n) ||
                s.original.size() != s.patched.size() || s.original.empty()) {
                printf("FAIL: malformed byte-patch candidate for %s\n", s.name);
                bad++;
            }
        }
        for (const auto& s : GetValuePatchSigs()) {
            int n = CountPatternBytes(s.pattern);
            if (n < 0 || s.site + static_cast<std::uint32_t>(s.size) > static_cast<std::uint32_t>(n) ||
                s.original.size() != static_cast<std::size_t>(s.size)) {
                printf("FAIL: malformed value-patch candidate for %s\n", s.name);
                bad++;
            }
        }
        if (bad) {
            failures += bad;
        } else {
            printf("PASS: all signatures parse and contain their site\n");
        }
    }

    // Value patches: 4 names (custom free play text is a code redirect, see dllmain.cpp); the timers carry both vanilla values (2.47
    // and 2.50 differ), the rest one.
    {
        const auto& sigs = GetValuePatchSigs();
        int names = 0;
        for (std::size_t i = 0; i < sigs.size(); ++i)
            if (i == 0 || std::string(sigs[i].name) != sigs[i - 1].name) ++names;

        if (names != 4) {
            printf("FAIL: %d distinct value-patch names, expected 6\n", names);
            failures++;
        } else if (CountValueCandidates(sigs, "map_selection_timer") != 2) {
            printf("FAIL: map_selection_timer should have 2 vanilla-value candidates\n");
            failures++;
        } else {
            printf("PASS: value-patch catalog has 4 names with expected candidate counts\n");
        }
    }

    // Legacy table: bypass_appuser_check for exactly the three known builds.
    {
        const auto& legacy = GetLegacyBytePatches();
        bool ok = legacy.size() == 3;
        for (const auto& p : legacy) {
            if (std::string(p.name) != "bypass_appuser_check") ok = false;
            if (p.time_date_stamp == 0 || p.address_of_entry_point == 0) ok = false;
        }
        if (!ok) {
            printf("FAIL: legacy table should hold bypass_appuser_check for 3 known builds\n");
            failures++;
        } else {
            printf("PASS: legacy table is TDS/AEP-gated for bypass_appuser_check\n");
        }
    }

    // IsPatchEnabled: a fresh temp ini with one enabled key must report
    // that key as enabled and any other key as disabled (default-off).
    {
        const char* ini_path = "patcher_logic_test.ini";
        DeleteFileA(ini_path);
        WritePrivateProfileStringA("patches", "enabled_patch", "1", ini_path);

        bool const enabled = IsPatchEnabled(ini_path, "enabled_patch");
        bool const disabled = IsPatchEnabled(ini_path, "never_written_patch");

        if (!enabled || disabled) {
            printf("FAIL: IsPatchEnabled returned enabled=%d disabled=%d (expected true/false)\n",
                   enabled, disabled);
            failures++;
        } else {
            printf("PASS: IsPatchEnabled reads the ini correctly\n");
        }

        DeleteFileA(ini_path);
    }

    // A missing ini file entirely must also resolve to disabled, never enabled.
    {
        const char* missing_ini_path = "patcher_logic_test_missing.ini";
        DeleteFileA(missing_ini_path);
        if (IsPatchEnabled(missing_ini_path, "anything")) {
            printf("FAIL: IsPatchEnabled returned true for a missing ini file\n");
            failures++;
        } else {
            printf("PASS: missing ini file correctly resolves to disabled\n");
        }
    }

    // IntToLittleEndianBytes: a well-known value/size pair, byte-for-byte.
    {
        std::vector<std::uint8_t> const bytes = IntToLittleEndianBytes(3, 4);
        std::vector<std::uint8_t> const expected = {0x03, 0x00, 0x00, 0x00};
        if (bytes != expected) {
            printf("FAIL: IntToLittleEndianBytes(3, 4) produced unexpected bytes\n");
            failures++;
        } else {
            printf("PASS: IntToLittleEndianBytes encodes little-endian correctly\n");
        }
    }

    // GetPatchIntValue: reads the configured value, falls back to the
    // given default if the key is absent.
    {
        const char* ini_path = "patcher_logic_test_value.ini";
        DeleteFileA(ini_path);
        WritePrivateProfileStringA("patches", "some_timer_value", "45", ini_path);

        int const configured = GetPatchIntValue(ini_path, "some_timer_value", 60);
        int const defaulted = GetPatchIntValue(ini_path, "never_written_value", 60);

        if (configured != 45 || defaulted != 60) {
            printf("FAIL: GetPatchIntValue returned configured=%d defaulted=%d (expected 45/60)\n",
                   configured, defaulted);
            failures++;
        } else {
            printf("PASS: GetPatchIntValue reads the configured value and falls back to the default\n");
        }

        DeleteFileA(ini_path);
    }

    // GetPatchTextValue: pads a short value with spaces to the exact
    // requested size, and truncates a value longer than that size.
    {
        const char* ini_path = "patcher_logic_test_text.ini";
        DeleteFileA(ini_path);
        WritePrivateProfileStringA("patches", "short_text", "HI", ini_path);
        WritePrivateProfileStringA("patches", "long_text", "TOO LONG TEXT", ini_path);

        std::vector<std::uint8_t> const padded = GetPatchTextValue(ini_path, "short_text", "fallback", 9);
        std::vector<std::uint8_t> const truncated = GetPatchTextValue(ini_path, "long_text", "fallback", 9);
        std::vector<std::uint8_t> const expected_padded = {'H', 'I', ' ', ' ', ' ', ' ', ' ', ' ', ' '};
        std::vector<std::uint8_t> const expected_truncated = {'T', 'O', 'O', ' ', 'L', 'O', 'N', 'G', ' '};

        if (padded != expected_padded || truncated != expected_truncated) {
            printf("FAIL: GetPatchTextValue did not pad/truncate as expected\n");
            failures++;
        } else {
            printf("PASS: GetPatchTextValue pads short text and truncates long text to the exact size\n");
        }

        DeleteFileA(ini_path);
    }

    if (failures > 0) {
        printf("%d test(s) FAILED\n", failures);
        return 1;
    }
    printf("All tests PASSED\n");
    return 0;
}
