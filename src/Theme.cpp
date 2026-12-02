/**
 * WebpTC — Total Commander WLX plugin for viewing WebP images.
 *
 * Copyright (c) 2026 LordDog
 * Open source — feel free to use, modify, and distribute.
 * Credits are appreciated but not required.
 */
#include "Theme.h"
#include "Settings.h"
#include "listplug.h"
#include <optional>
#include <string>
#include <cwchar>
#include <cwctype>

namespace {

// Werte: dezimal (R + 256*G + 65536*B) oder hex "$BBGGRR"; -1 = Standard.
std::optional<COLORREF> IniColor(const std::wstring& ini, const wchar_t* section, const wchar_t* key)
{
    if (ini.empty()) return std::nullopt;
    wchar_t buf[64];
    GetPrivateProfileStringW(section, key, L"", buf, 64, ini.c_str());
    const wchar_t* v = buf;
    while (*v && iswspace(*v)) ++v;
    if (!*v) return std::nullopt;
    long long value = 0;
    if (*v == L'$') value = (long long)wcstoull(v + 1, nullptr, 16);
    else value = wcstoll(v, nullptr, 10);
    if (value < 0) return std::nullopt;
    return (COLORREF)(value & 0xFFFFFF);
}

bool WindowsAppsDark()
{
    DWORD value = 1, size = sizeof(value);
    if (RegGetValueW(HKEY_CURRENT_USER,
                     L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                     L"AppsUseLightTheme", RRF_RT_REG_DWORD, nullptr, &value, &size) != ERROR_SUCCESS)
        return false;
    return value == 0;
}

} // namespace

namespace Theme {

COLORREF Blend(COLORREF a, COLORREF b, double t)
{
    auto mix = [t](int x, int y) { return (BYTE)(x + (y - x) * t + 0.5); };
    return RGB(mix(GetRValue(a), GetRValue(b)), mix(GetGValue(a), GetGValue(b)), mix(GetBValue(a), GetBValue(b)));
}

bool TcIsDark(int showFlags)
{
    if (showFlags & lcp_darkmode) return true;
    if (Settings::DarkFlagsReliable()) return false;
    // Ohne verlässliche Flags (alte TC-Version, Test-Host): wincmd.ini
    // [Configuration] DarkMode = 0 aus, 1 wie Apps, 2 ein.
    std::wstring ini = Settings::TcIniPath();
    if (ini.empty()) return false;
    int mode = (int)GetPrivateProfileIntW(L"Configuration", L"DarkMode", 0, ini.c_str());
    return mode == 2 || (mode == 1 && WindowsAppsDark());
}

Palette Make(bool tcDark)
{
    const std::wstring tcIni = Settings::TcIniPath();
    const wchar_t* section = tcDark ? L"ColorsDark" : L"Colors";
    const std::wstring ini = tcIni.empty() ? std::wstring() : Settings::TcSectionFile(tcIni, section);
    auto color = [&](const wchar_t* key, COLORREF def) { return IniColor(ini, section, key).value_or(def); };

    Palette p{};
    p.dark = tcDark;
    if (tcDark) {
        // Vorgaben = TC-Darkmode ohne eigene Farben
        p.bg = color(L"BackColor", RGB(0x20, 0x20, 0x20));
        p.fg = color(L"ForeColor", RGB(0xDC, 0xDC, 0xDC));
    } else {
        p.bg = color(L"BackColor", GetSysColor(COLOR_WINDOW));
        p.fg = color(L"ForeColor", GetSysColor(COLOR_WINDOWTEXT));
    }
    p.checkA = Blend(p.bg, p.fg, tcDark ? 0.06 : 0.04);
    p.checkB = Blend(p.bg, p.fg, tcDark ? 0.16 : 0.13);
    return p;
}

} // namespace Theme
