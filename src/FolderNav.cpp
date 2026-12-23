/**
 * WebpTC — Total Commander WLX plugin for viewing WebP images.
 *
 * Copyright (c) 2026 LordDog
 * Open source — feel free to use, modify, and distribute.
 * Credits are appreciated but not required.
 */
#include "FolderNav.h"
#include <windows.h>
#include <algorithm>

namespace FolderNav {

namespace {

// Wie ListGetDetectString in plugin.cpp
const wchar_t* const kExtensions[] = { L"webp", L"png", L"jpg", L"jpeg", L"jpe", L"jfif", L"gif",
                                       L"jp2",  L"j2k", L"j2c", L"jpc",  L"jpf", L"jpx",  L"bnr" };

} // namespace

bool SameName(const std::wstring& a, const std::wstring& b)
{
    return CompareStringOrdinal(a.c_str(), (int)a.size(), b.c_str(), (int)b.size(), TRUE) == CSTR_EQUAL;
}

bool IsImageName(const std::wstring& name)
{
    const size_t dot = name.find_last_of(L'.');
    if (dot == std::wstring::npos || name.find_first_of(L"\\/", dot) != std::wstring::npos) return false;
    const std::wstring ext = name.substr(dot + 1);
    for (const wchar_t* e : kExtensions)
        if (SameName(ext, e)) return true;
    return false;
}

int Compare(const std::wstring& a, const std::wstring& b)
{
    const int r = CompareStringEx(LOCALE_NAME_USER_DEFAULT, NORM_IGNORECASE | SORT_DIGITSASNUMBERS, a.c_str(),
                                  (int)a.size(), b.c_str(), (int)b.size(), nullptr, nullptr, 0);
    if (r == CSTR_LESS_THAN) return -1;
    if (r == CSTR_GREATER_THAN) return 1;
    // Gleich (nur Groß-/Kleinschreibung verschieden) oder Fehler: trotzdem
    // eine feste Reihenfolge, sonst springt das Blättern hin und her.
    const int o = a.compare(b);
    return o < 0 ? -1 : o > 0 ? 1 : 0;
}

std::vector<std::wstring> ListImages(const std::wstring& folder, const std::wstring& keep)
{
    std::vector<std::wstring> names;
    WIN32_FIND_DATAW fd;
    const HANDLE h = FindFirstFileExW((folder + L"*").c_str(), FindExInfoBasic, &fd, FindExSearchNameMatch,
                                      nullptr, FIND_FIRST_EX_LARGE_FETCH);
    if (h == INVALID_HANDLE_VALUE) return names;
    do {
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
        const std::wstring name = fd.cFileName;
        if (!IsImageName(name)) continue;
        if ((fd.dwFileAttributes & FILE_ATTRIBUTE_HIDDEN) && !SameName(name, keep)) continue;
        names.push_back(name);
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    std::sort(names.begin(), names.end(),
              [](const std::wstring& a, const std::wstring& b) { return Compare(a, b) < 0; });
    return names;
}

int Neighbor(const std::vector<std::wstring>& names, const std::wstring& current, int dir, bool& wrapped)
{
    wrapped = false;
    const int n = (int)names.size();
    if (n == 0) return -1;
    int at = -1;
    for (int i = 0; i < n; ++i)
        if (SameName(names[(size_t)i], current)) {
            at = i;
            break;
        }
    int next;
    if (at >= 0) {
        next = at + (dir > 0 ? 1 : -1);
    } else {
        int pos = 0;   // hier stünde 'current'
        while (pos < n && Compare(names[(size_t)pos], current) < 0) ++pos;
        next = dir > 0 ? pos : pos - 1;
    }
    if (next >= n) {
        next = 0;
        wrapped = true;
    } else if (next < 0) {
        next = n - 1;
        wrapped = true;
    }
    return next;
}

} // namespace FolderNav
