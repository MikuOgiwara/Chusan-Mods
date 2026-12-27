#include "patch_table.h"
#include <windows.h>

#include <cstring>

#include "patch_sigs.inc"

const std::vector<BytePatchSig>& GetBytePatchSigs() {
    static const std::vector<BytePatchSig> v(std::begin(kBytePatchSigs), std::end(kBytePatchSigs));
    return v;
}

const std::vector<ValuePatchSig>& GetValuePatchSigs() {
    static const std::vector<ValuePatchSig> v(std::begin(kValuePatchSigs), std::end(kValuePatchSigs));
    return v;
}

const std::vector<LegacyBytePatch>& GetLegacyBytePatches() {
    static const std::vector<LegacyBytePatch> v(std::begin(kLegacyBytePatches), std::end(kLegacyBytePatches));
    return v;
}

bool IsPatchEnabled(const std::string& ini_path, const char* patch_name) {
    return GetPrivateProfileIntA("patches", patch_name, 0, ini_path.c_str()) != 0;
}

int GetPatchIntValue(const std::string& ini_path, const char* value_key, int default_value) {
    return GetPrivateProfileIntA("patches", value_key, default_value, ini_path.c_str());
}

std::vector<std::uint8_t> GetPatchTextValue(
        const std::string& ini_path, const char* value_key, const std::string& default_text, int size) {
    char buf[256]{};
    GetPrivateProfileStringA(
            "patches", value_key, default_text.c_str(), buf, sizeof(buf), ini_path.c_str());

    std::vector<std::uint8_t> result(static_cast<size_t>(size), ' ');
    size_t const text_len = std::strlen(buf);
    size_t const target_size = static_cast<size_t>(size);
    size_t const copy_len = text_len < target_size ? text_len : target_size;
    std::memcpy(result.data(), buf, copy_len);
    return result;
}

std::vector<std::uint8_t> IntToLittleEndianBytes(int value, int size) {
    std::vector<std::uint8_t> result(static_cast<size_t>(size));
    for (int i = 0; i < size; ++i) {
        result[static_cast<size_t>(i)] = static_cast<std::uint8_t>((value >> (8 * i)) & 0xFF);
    }
    return result;
}
