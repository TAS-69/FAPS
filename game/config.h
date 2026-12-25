#pragma once

// Where FAPS's settings live. Two files, both in bin64:
// - FAPS.ini is the one the mod ships. DMM puts it back as shipped on every install and update.
// - FAPS\Settings.ini holds what was changed, in game or by hand, so an update keeps it.
// Reading looks in Settings.ini first, then FAPS.ini, then takes the fallback. Saving writes Settings.ini alone, and
// a value the same as FAPS.ini's comes out of it again, so a later FAPS.ini can still change what was never changed.
// [Keys] goes its own way (keys.h): a key stays in Settings.ini whenever it isn't F.A.P.S's own.

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cwchar>
#include <filesystem>
#include <string>

namespace faps::config {

// The game's own folder (bin64): beside the executable, whatever the working folder is.
inline const std::filesystem::path& folder() {
    static const std::filesystem::path place = [] {
        wchar_t path[32768]{};
        const auto length = GetModuleFileNameW(nullptr, path, 32768);
        return length && length < 32768 ? std::filesystem::path(path).parent_path() : std::filesystem::path(L".");
    }();
    return place;
}
inline std::wstring shipped() { return (folder() / L"FAPS.ini").wstring(); }
inline std::wstring own() { return (folder() / L"FAPS" / L"Settings.ini").wstring(); }

// A value as text from one file; false when that file has no such key.
inline bool textIn(const std::wstring& file, const wchar_t* section, const wchar_t* key, std::wstring& value) {
    static constexpr wchar_t absent[] = L"\x01";
    wchar_t text[512]{};
    GetPrivateProfileStringW(section, key, absent, text, 512, file.c_str());
    if (std::wcscmp(text, absent) == 0) return false;
    value = text;
    return true;
}

inline std::wstring text(const wchar_t* section, const wchar_t* key, const wchar_t* fallback = L"") {
    std::wstring value;
    if (textIn(own(), section, key, value) || textIn(shipped(), section, key, value)) return value;
    return fallback;
}
inline int number(const wchar_t* section, const wchar_t* key, int fallback) {
    const auto value = text(section, key);
    return value.empty() ? fallback : _wtoi(value.c_str());
}

// Told after this mod writes Settings.ini, so it can keep a fingerprint of the file as it last wrote it and tell a
// change someone else made from its own. None by default.
inline void (*settingsWritten)() = nullptr;

// Takes a value out of the Settings.ini at `file` (a full path: the tests give their own).
inline void removeFrom(const std::wstring& file, const wchar_t* section, const wchar_t* key) {
    std::error_code ignored;
    if (!std::filesystem::exists(file, ignored)) return;
    WritePrivateProfileStringW(section, key, nullptr, file.c_str());
    // A section left with nothing in it goes too, header and all.
    wchar_t left[4]{};
    if (GetPrivateProfileSectionW(section, left, 4, file.c_str()) == 0) WritePrivateProfileStringW(section, nullptr, nullptr, file.c_str());
    if (settingsWritten) settingsWritten();
}
// Puts a value in the Settings.ini at `file`, making its folder first.
inline void writeTo(const std::wstring& file, const wchar_t* section, const wchar_t* key, const std::wstring& value) {
    std::error_code ignored;
    std::filesystem::create_directories(std::filesystem::path(file).parent_path(), ignored);
    WritePrivateProfileStringW(section, key, value.c_str(), file.c_str());
    if (settingsWritten) settingsWritten();
}
inline void remove(const wchar_t* section, const wchar_t* key) { removeFrom(own(), section, key); }
inline void write(const wchar_t* section, const wchar_t* key, const std::wstring& value) { writeTo(own(), section, key, value); }

// Saves a whole number: kept in Settings.ini while it differs from FAPS.ini's (or the fallback, when FAPS.ini has none).
inline void save(const wchar_t* section, const wchar_t* key, int value, int fallback) {
    std::wstring base;
    const int shippedValue = textIn(shipped(), section, key, base) && !base.empty() ? _wtoi(base.c_str()) : fallback;
    if (value == shippedValue) remove(section, key);
    else write(section, key, std::to_wstring(value));
}
// The same for a number with a fraction.
inline void save(const wchar_t* section, const wchar_t* key, float value, float fallback) {
    std::wstring base;
    const float shippedValue = textIn(shipped(), section, key, base) && !base.empty() ? static_cast<float>(_wtof(base.c_str())) : fallback;
    if (std::fabs(value - shippedValue) <= 1e-5f * (std::max)(1.f, std::fabs(shippedValue))) {
        remove(section, key);
        return;
    }
    wchar_t text[64]{};
    std::swprintf(text, 64, L"%g", static_cast<double>(value));
    write(section, key, text);
}

}  // namespace faps::config
