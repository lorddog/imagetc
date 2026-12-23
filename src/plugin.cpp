/**
 * WebpTC — Total Commander WLX plugin for viewing WebP images.
 *
 * Copyright (c) 2026 LordDog
 * Open source — feel free to use, modify, and distribute.
 * Credits are appreciated but not required.
 */
#include <windows.h>
#include <memory>
#include <string>
#include <unordered_map>
#include "listplug.h"
#include "ConvertDialog.h"
#include "ImageView.h"
#include "Settings.h"

HINSTANCE g_hInst = nullptr;

// Alle Lister-Aufrufe kommen aus dem UI-Thread von Total Commander.
static std::unordered_map<HWND, std::unique_ptr<ImageView>> g_views;

static ImageView* GetView(HWND hwnd)
{
    auto it = g_views.find(hwnd);
    return it != g_views.end() ? it->second.get() : nullptr;
}

static std::wstring AnsiToWide(const char* s)
{
    if (!s || !*s) return {};
    int n = MultiByteToWideChar(CP_ACP, 0, s, -1, nullptr, 0);
    if (n <= 1) return {};
    std::wstring w((size_t)n, L'\0');
    MultiByteToWideChar(CP_ACP, 0, s, -1, w.data(), n);
    w.resize((size_t)n - 1);
    return w;
}

BOOL APIENTRY DllMain(HMODULE hMod, DWORD reason, LPVOID reserved)
{
    if (reason == DLL_PROCESS_ATTACH) {
        g_hInst = hMod;
        DisableThreadLibraryCalls(hMod);
        ImageView::RegisterWindowClass(hMod);
        ConvertDialog::RegisterClasses(hMod);
    } else if (reason == DLL_PROCESS_DETACH && !reserved) {
        // Beim Entladen (FreeLibrary) die Fensterklasse freigeben, sonst zeigt
        // sie nach erneutem Laden auf die alte WndProc-Adresse.
        ImageView::UnregisterWindowClass(hMod);
        ConvertDialog::UnregisterClasses(hMod);
    }
    return TRUE;
}

// ── WLX-Exporte ──────────────────────────────────────────────────────────────
// Keine Ausnahme darf die __stdcall-Grenze zu Total Commander überqueren.

HWND __stdcall ListLoad(HWND ParentWin, char* FileToLoad, int ShowFlags)
{
    try {
        std::wstring w = AnsiToWide(FileToLoad);
        return w.empty() ? nullptr : ListLoadW(ParentWin, w.data(), ShowFlags);
    } catch (...) {
        return nullptr;
    }
}

HWND __stdcall ListLoadW(HWND ParentWin, WCHAR* FileToLoad, int ShowFlags)
{
    try {
        if (!ParentWin || !FileToLoad || !FileToLoad[0]) return nullptr;
        Settings::Log(L"ListLoadW flags=0x%X file=%ls", ShowFlags, FileToLoad);
        // Bei jedem Öffnen neu: die Sprache von TC kann sich geändert haben.
        Settings::ApplyLanguage();
        auto view = ImageView::Create(ParentWin, FileToLoad, ShowFlags);
        if (!view) return nullptr;
        HWND hwnd = view->Hwnd();
        g_views[hwnd] = std::move(view);
        return hwnd;
    } catch (...) {
        Settings::Log(L"ListLoadW: exception");
        return nullptr;
    }
}

int __stdcall ListLoadNext(HWND ParentWin, HWND ListWin, char* FileToLoad, int ShowFlags)
{
    try {
        std::wstring w = AnsiToWide(FileToLoad);
        return w.empty() ? LISTPLUGIN_ERROR : ListLoadNextW(ParentWin, ListWin, w.data(), ShowFlags);
    } catch (...) {
        return LISTPLUGIN_ERROR;
    }
}

int __stdcall ListLoadNextW(HWND /*ParentWin*/, HWND ListWin, WCHAR* FileToLoad, int ShowFlags)
{
    try {
        if (!FileToLoad || !FileToLoad[0]) return LISTPLUGIN_ERROR;
        ImageView* view = GetView(ListWin);
        if (!view) return LISTPLUGIN_ERROR;
        Settings::Log(L"ListLoadNextW flags=0x%X file=%ls", ShowFlags, FileToLoad);
        Settings::ApplyLanguage();
        return view->LoadNext(FileToLoad, ShowFlags) ? LISTPLUGIN_OK : LISTPLUGIN_ERROR;
    } catch (...) {
        Settings::Log(L"ListLoadNextW: exception");
        return LISTPLUGIN_ERROR;
    }
}

void __stdcall ListCloseWindow(HWND ListWin)
{
    try {
        auto it = g_views.find(ListWin);
        if (it == g_views.end()) {
            DestroyWindow(ListWin);
            return;
        }
        g_views.erase(it);   // ~ImageView zerstört das Fenster
    } catch (...) {
    }
}

// Welche Dateien TC dem Plugin anbietet. TC fragt das nur beim Installieren
// ab und speichert es in der wincmd.ini (ListerPlugins, n_detect). Erkannt
// wird danach am Inhalt: passt er zu keinem Format, nimmt TC einen anderen
// Viewer.
// MULTIMEDIA (laut WLX-SDK immer wahr) gibt dem Plugin Vorrang vor dem
// eingebauten Bildbetrachter von TC; ohne zeigt TC PNG, JPG, GIF usw. selbst an.
void __stdcall ListGetDetectString(char* DetectString, int maxlen)
{
    static const char full[] = "MULTIMEDIA & (EXT=\"WEBP\" | EXT=\"PNG\" | EXT=\"JPG\" | EXT=\"JPEG\" | EXT=\"JPE\" | "
                               "EXT=\"JFIF\" | EXT=\"GIF\" | EXT=\"JP2\" | EXT=\"J2K\" | EXT=\"J2C\" | EXT=\"JPC\" | "
                               "EXT=\"JPF\" | EXT=\"JPX\" | EXT=\"BNR\")";
    static const char webpOnly[] = "MULTIMEDIA & EXT=\"WEBP\"";
    if (!DetectString || maxlen <= 0) return;
    Settings::Log(L"ListGetDetectString maxlen=%d", maxlen);
    // Abgeschnitten wäre der Ausdruck ungültig: dann nur WebP
    const char* s = maxlen > (int)sizeof(full) ? full : maxlen > (int)sizeof(webpOnly) ? webpOnly : "EXT=\"WEBP\"";
    strncpy_s(DetectString, (size_t)maxlen, s, _TRUNCATE);
}

int __stdcall ListSendCommand(HWND ListWin, int Command, int Parameter)
{
    try {
        ImageView* view = GetView(ListWin);
        if (!view) return LISTPLUGIN_ERROR;
        switch (Command) {
        case lc_newparams:
            // Kommt u. a. beim Umschalten zwischen Dark- und Normalmodus. Die
            // übrigen Flags (Umbruch, Zeichensatz …) betreffen nur Text.
            Settings::Log(L"lc_newparams 0x%X", Parameter);
            view->NewParams(Parameter);
            return LISTPLUGIN_OK;
        case lc_copy:
            return view->CopyToClipboard() ? LISTPLUGIN_OK : LISTPLUGIN_ERROR;
        default:
            return LISTPLUGIN_ERROR;
        }
    } catch (...) {
        return LISTPLUGIN_ERROR;
    }
}

void __stdcall ListSetDefaultParams(ListDefaultParamStruct* dps)
{
    try {
        if (!dps) return;
        Settings::SetPluginIni(AnsiToWide(dps->DefaultIniName));
        Settings::SetInterfaceVersion(dps->PluginInterfaceVersionHi, dps->PluginInterfaceVersionLow);
        Settings::Log(L"WebpTC loaded, interface %lu.%lu, ini %ls", dps->PluginInterfaceVersionHi,
                      dps->PluginInterfaceVersionLow, Settings::PluginIni().c_str());
    } catch (...) {
    }
}
