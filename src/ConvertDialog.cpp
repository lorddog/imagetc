/**
 * WebpTC — Total Commander WLX plugin for viewing WebP images.
 *
 * Copyright (c) 2026 LordDog
 * Open source — feel free to use, modify, and distribute.
 * Credits are appreciated but not required.
 */
#include "ConvertDialog.h"
#include "Converter.h"
#include "D2DUtil.h"
#include "Lang.h"
#include "Settings.h"
#include "Theme.h"
#include "Viewport.h"
#include "ImageFile.h"
#include <windowsx.h>
#include <commctrl.h>
#include <commdlg.h>
#include <dwmapi.h>
#include <dwrite.h>
#include <uxtheme.h>
#include <algorithm>
#include <condition_variable>
#include <cwctype>
#include <mutex>
#include <optional>
#include <thread>

extern HINSTANCE g_hInst;

using Converter::Format;
using D2DUtil::ToColor;
using Lang::Fmt;
using Lang::Tr;
using Microsoft::WRL::ComPtr;

namespace {

constexpr wchar_t kDlgClass[] = L"WebpTCConvert";
constexpr wchar_t kPaneClass[] = L"WebpTCPreview";

// Steuerelement-IDs (der Test-Host benutzt dieselben Zahlen).
// IDOK = Speichern unter …, IDCANCEL = Abbrechen.
enum : int {
    CTL_FORMAT_LABEL = 100,
    CTL_PNG = 101,
    CTL_JPG = 102,
    CTL_QUALITY_LABEL = 103,
    CTL_QUALITY = 104,        // Schieberegler
    CTL_QUALITY_EDIT = 105,   // Zahl
    CTL_SIZE = 106,
    CTL_HINT = 107,
    CTL_PREVIEW = 108,
    CTL_PREVIEW_HINT = 109,
    CTL_JP2 = 110,
    CTL_GIF = 111,
};

constexpr UINT     WM_APP_ENCODED = WM_APP + 1;
constexpr UINT_PTR kTimerEncode = 1;
constexpr UINT     kDebounceMs = 150;   // Schieberegler: erst kodieren, wenn er kurz ruht
constexpr int      kDefaultQuality = 85;
constexpr UINT_PTR kTimerBadge = 1;     // Vorschau: Zoom-Anzeige ausblenden
constexpr UINT     kBadgeMs = 1500;

std::wstring FileName(const std::wstring& path)
{
    const size_t slash = path.find_last_of(L"\\/");
    return slash == std::wstring::npos ? path : path.substr(slash + 1);
}

std::wstring Folder(const std::wstring& path)
{
    const size_t slash = path.find_last_of(L"\\/");
    return slash == std::wstring::npos ? std::wstring() : path.substr(0, slash);
}

std::wstring LongPath(const std::wstring& p)
{
    wchar_t buf[MAX_PATH * 4];
    const DWORD n = GetLongPathNameW(p.c_str(), buf, (DWORD)(sizeof(buf) / sizeof(buf[0])));
    return n > 0 && n < sizeof(buf) / sizeof(buf[0]) ? std::wstring(buf) : p;
}

std::wstring Lower(std::wstring s)
{
    for (auto& c : s) c = (wchar_t)std::towlower(c);
    return s;
}

// Liegt die Datei in einem Temp-Ordner? (Bilder aus Archiven zeigt TC aus
// %TEMP%\_tc… — dort gespeichert wäre die Datei bald weg.)
bool InTempFolder(const std::wstring& folder)
{
    wchar_t tmp[MAX_PATH + 1];
    if (!GetTempPathW(MAX_PATH + 1, tmp)) return false;
    std::wstring t = Lower(LongPath(tmp)), f = Lower(LongPath(folder)) + L"\\";
    if (!t.empty() && t.back() != L'\\') t += L'\\';
    return f.compare(0, t.size(), t) == 0;
}

// "JPEG 2000" als erster Teil eines Worts: im Deutschen mit Bindestrichen
// gekoppelt ("JPEG-2000-Datei"), im Englischen unverändert.
std::wstring Compound(std::wstring name)
{
    if (Lang::IsGerman()) std::replace(name.begin(), name.end(), L' ', L'-');
    return name;
}

// Vorschlag zum Speichern: der Name der Quelle mit neuer Endung. Hieße das
// Ziel wie die Quelle selbst (etwa JPG nach JPG), "name (2).jpg" usw.
std::wstring SuggestedName(const std::wstring& sourcePath, Converter::Format fmt)
{
    std::wstring name = Converter::TargetFileName(sourcePath, fmt);
    const std::wstring dir = Folder(sourcePath);
    if (Lower(name) != Lower(FileName(sourcePath))) return name;
    const size_t dot = name.find_last_of(L'.');
    const std::wstring stem = name.substr(0, dot), ext = name.substr(dot);
    for (int i = 2; i < 100; ++i) {
        name = stem + L" (" + std::to_wstring(i) + L")" + ext;
        if (dir.empty() || GetFileAttributesW((dir + L"\\" + name).c_str()) == INVALID_FILE_ATTRIBUTES) break;
    }
    return name;
}

std::wstring StripAmp(const std::wstring& s)
{
    std::wstring r;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == L'&' && i + 1 < s.size()) ++i;
        r += s[i];
    }
    return r;
}

// ── Vorschau ─────────────────────────────────────────────────────────────────

class PreviewPane {
public:
    HWND hwnd = nullptr;

    bool Create(HWND parent, const Palette& pal);
    // px muss gültig bleiben, bis SetImage erneut aufgerufen wird. Gleich große
    // Bilder (andere Qualität) behalten Zoom und Ausschnitt.
    void SetImage(const uint8_t* px, int w, int h, bool alpha);
    void SetBusy(bool busy);

    static LRESULT CALLBACK Proc(HWND, UINT, WPARAM, LPARAM);

private:
    LRESULT Handle(UINT msg, WPARAM wp, LPARAM lp);
    int  Px(int v) const { return MulDiv(v, (int)m_dpi, 96); }
    void Invalidate() { if (hwnd) InvalidateRect(hwnd, nullptr, FALSE); }
    bool CreateDevice();
    void DiscardDevice();
    bool EnsureBitmap();
    void Render();
    void DrawBadge(const std::wstring& text, bool top);
    void Zoomed() { ShowZoom(); UpdateCursor(); Invalidate(); }
    // Zoom-Anzeige kurz einblenden (wie im Betrachter), sonst verdeckt sie das Bild
    void ShowZoom() { m_zoomBadge = true; SetTimer(hwnd, kTimerBadge, kBadgeMs, nullptr); }
    void UpdateCursor();
    void OnKey(UINT vk);

    Palette        m_pal{};
    UINT           m_dpi = 96;
    const uint8_t* m_px = nullptr;
    int            m_w = 0, m_h = 0;
    bool           m_alpha = false;
    bool           m_dirty = false;
    bool           m_busy = false;
    bool           m_focus = false;
    bool           m_zoomBadge = false;
    int            m_factor = 1;   // Bitmap um diesen Faktor kleiner als das Bild
    std::wstring   m_renderError;
    Viewport       m_vp;

    ComPtr<ID2D1Factory>          m_factory;
    ComPtr<IDWriteFactory>        m_dwrite;
    ComPtr<ID2D1HwndRenderTarget> m_rt;
    ComPtr<ID2D1DeviceContext>    m_dc;
    ComPtr<ID2D1Bitmap>           m_bitmap;
    ComPtr<ID2D1BitmapBrush>      m_checker;
    ComPtr<ID2D1SolidColorBrush>  m_brush;
    ComPtr<IDWriteTextFormat>     m_badgeFormat, m_msgFormat;

    bool  m_dragging = false;
    POINT m_dragLast{};
    int   m_wheelAccum = 0;
};

bool PreviewPane::Create(HWND parent, const Palette& pal)
{
    m_pal = pal;
    if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, m_factory.GetAddressOf()))) return false;
    if (FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                   reinterpret_cast<IUnknown**>(m_dwrite.GetAddressOf()))))
        return false;
    hwnd = CreateWindowExW(0, kPaneClass, nullptr, WS_CHILD | WS_VISIBLE | WS_TABSTOP, 0, 0, 10, 10, parent,
                           (HMENU)(INT_PTR)CTL_PREVIEW, g_hInst, this);
    if (!hwnd) return false;
    m_dpi = GetDpiForWindow(hwnd);
    if (!m_dpi) m_dpi = 96;
    return true;
}

void PreviewPane::SetImage(const uint8_t* px, int w, int h, bool alpha)
{
    const bool sameSize = m_vp.ImageWidth() == w && m_vp.ImageHeight() == h && w > 0;
    m_px = px;
    m_w = w;
    m_h = h;
    m_alpha = alpha;
    if (sameSize && m_bitmap) {
        m_dirty = true;   // Inhalt in die vorhandene Bitmap kopieren
    } else {
        m_bitmap.Reset();
        m_renderError.clear();
    }
    if (!sameSize) {
        m_vp.SetImage(w, h);
        ShowZoom();
    }
    UpdateCursor();
    Invalidate();
}

void PreviewPane::SetBusy(bool busy)
{
    if (m_busy == busy) return;
    m_busy = busy;
    Invalidate();
}

bool PreviewPane::CreateDevice()
{
    if (m_rt) return true;
    RECT rc;
    GetClientRect(hwnd, &rc);
    const D2D1_RENDER_TARGET_PROPERTIES props = D2D1::RenderTargetProperties(
        D2D1_RENDER_TARGET_TYPE_DEFAULT, D2D1::PixelFormat(), 96.0f, 96.0f);
    const D2D1_HWND_RENDER_TARGET_PROPERTIES hwndProps = D2D1::HwndRenderTargetProperties(
        hwnd, D2D1::SizeU((UINT32)std::max<LONG>(rc.right, 1), (UINT32)std::max<LONG>(rc.bottom, 1)));
    if (FAILED(m_factory->CreateHwndRenderTarget(props, hwndProps, m_rt.GetAddressOf()))) return false;
    m_rt.As(&m_dc);
    if (FAILED(m_rt->CreateSolidColorBrush(ToColor(m_pal.fg), m_brush.GetAddressOf()))) {
        DiscardDevice();
        return false;
    }
    return true;
}

void PreviewPane::DiscardDevice()
{
    m_bitmap.Reset();
    m_checker.Reset();
    m_brush.Reset();
    m_dc.Reset();
    m_rt.Reset();
}

bool PreviewPane::EnsureBitmap()
{
    if (!m_px || m_w <= 0 || m_h <= 0) return false;
    // Verkleinerte Bitmap (Bild größer als die Grafikkarte erlaubt): neu berechnen
    if (m_bitmap && m_dirty && m_factor > 1) m_bitmap.Reset();
    if (m_bitmap) {
        if (m_dirty) m_bitmap->CopyFromMemory(nullptr, m_px, (UINT32)m_w * 4);
        m_dirty = false;
        return true;
    }
    if (!m_renderError.empty()) return false;
    const HRESULT hr = D2DUtil::CreateFittedBitmap(m_rt.Get(), m_px, m_w, m_h, m_factor, m_bitmap.GetAddressOf());
    if (FAILED(hr)) {
        if (hr == E_OUTOFMEMORY)
            m_renderError = Tr(L"No preview: not enough memory.", L"Keine Vorschau: Nicht genug Speicher.");
        else if (hr != D2DERR_RECREATE_TARGET)
            m_renderError = Tr(L"No preview: not enough graphics memory.",
                               L"Keine Vorschau: Nicht genug Grafikspeicher.");
        return false;
    }
    m_dirty = false;
    return true;
}

void PreviewPane::Render()
{
    if (!CreateDevice()) return;
    if (!m_checker) D2DUtil::MakeChecker(m_rt.Get(), m_pal.checkA, m_pal.checkB, std::max(Px(8), 2), m_checker);
    if (!m_badgeFormat)
        m_dwrite->CreateTextFormat(L"Segoe UI", nullptr, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_FONT_STYLE_NORMAL,
                                   DWRITE_FONT_STRETCH_NORMAL, 9.0f * m_dpi / 72.0f, L"",
                                   m_badgeFormat.GetAddressOf());
    if (!m_msgFormat &&
        SUCCEEDED(m_dwrite->CreateTextFormat(L"Segoe UI", nullptr, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL,
                                             DWRITE_FONT_STRETCH_NORMAL, 10.0f * m_dpi / 72.0f, L"",
                                             m_msgFormat.GetAddressOf()))) {
        m_msgFormat->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        m_msgFormat->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    }

    m_rt->BeginDraw();
    m_rt->SetTransform(D2D1::Matrix3x2F::Identity());
    m_rt->Clear(ToColor(m_pal.bg));
    const D2D1_SIZE_F size = m_rt->GetSize();
    if (EnsureBitmap()) {
        const double s = m_vp.Scale();
        const float x = (float)std::round(m_vp.OffsetX()), y = (float)std::round(m_vp.OffsetY());
        const D2D1_RECT_F dest = { x, y, x + (float)(m_w * s), y + (float)(m_h * s) };
        if (m_alpha && m_checker) m_rt->FillRectangle(dest, m_checker.Get());
        D2DUtil::DrawScaled(m_rt.Get(), m_dc.Get(), m_bitmap.Get(), dest, s, m_factor);
        std::wstring zoom = D2DUtil::PercentText(s);
        if (m_vp.IsFit()) zoom = Fmt(Tr(L"Fit · %1", L"Eingepasst · %1"), { zoom });
        if (m_zoomBadge) DrawBadge(zoom, false);
    } else if (!m_renderError.empty() && m_msgFormat && m_brush) {
        const float margin = (float)Px(16);
        m_brush->SetColor(ToColor(m_pal.fg));
        m_rt->DrawText(m_renderError.c_str(), (UINT32)m_renderError.size(), m_msgFormat.Get(),
                       { margin, margin, std::max(margin, size.width - margin), std::max(margin, size.height - margin) },
                       m_brush.Get());
    }
    if (m_busy) DrawBadge(Tr(L"Calculating …", L"Wird berechnet …"), true);
    if (m_brush) {
        // Rahmen; mit Tastaturfokus deutlicher
        const float bw = m_focus ? 2.0f : 1.0f;
        m_brush->SetColor(ToColor(m_pal.fg, m_focus ? 0.75f : 0.22f));
        m_rt->DrawRectangle({ bw / 2, bw / 2, size.width - bw / 2, size.height - bw / 2 }, m_brush.Get(), bw);
    }
    if (m_rt->EndDraw() == D2DERR_RECREATE_TARGET) {
        DiscardDevice();
        Invalidate();
    }
}

// Kleines dunkles Schild unten rechts (Zoom) bzw. oben rechts (Arbeit läuft)
void PreviewPane::DrawBadge(const std::wstring& text, bool top)
{
    if (!m_badgeFormat || !m_brush) return;
    const D2D1_SIZE_F size = m_rt->GetSize();
    ComPtr<IDWriteTextLayout> layout;
    if (FAILED(m_dwrite->CreateTextLayout(text.c_str(), (UINT32)text.size(), m_badgeFormat.Get(), size.width,
                                          size.height, layout.GetAddressOf())))
        return;
    DWRITE_TEXT_METRICS tm{};
    layout->GetMetrics(&tm);
    const float padX = (float)Px(8), padY = (float)Px(3), margin = (float)Px(8);
    const float w = tm.width + 2 * padX, h = tm.height + 2 * padY;
    const float left = std::max(0.0f, size.width - margin - w);
    const float y = top ? margin : std::max(0.0f, size.height - margin - h);
    m_brush->SetColor(D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.68f));
    m_rt->FillRoundedRectangle({ { left, y, left + w, y + h }, (float)Px(4), (float)Px(4) }, m_brush.Get());
    m_brush->SetColor(D2D1::ColorF(1.0f, 1.0f, 1.0f, 1.0f));
    m_rt->DrawTextLayout(D2D1::Point2F(left + padX, y + padY), layout.Get(), m_brush.Get());
}

void PreviewPane::UpdateCursor()
{
    POINT pt;
    if (!hwnd || !GetCursorPos(&pt) || WindowFromPoint(pt) != hwnd) return;
    SendMessageW(hwnd, WM_SETCURSOR, (WPARAM)hwnd, MAKELPARAM(HTCLIENT, WM_MOUSEMOVE));
}

void PreviewPane::OnKey(UINT vk)
{
    if (!m_px) return;
    const double cx = m_vp.ViewWidth() / 2.0, cy = m_vp.ViewHeight() / 2.0;
    const int stepX = std::max(Px(32), m_vp.ViewWidth() / 10), stepY = std::max(Px(32), m_vp.ViewHeight() / 10);
    switch (vk) {
    case VK_OEM_PLUS: case VK_ADD:       m_vp.ZoomStep(+1, cx, cy); break;
    case VK_OEM_MINUS: case VK_SUBTRACT: m_vp.ZoomStep(-1, cx, cy); break;
    case '0': case VK_NUMPAD0: case VK_MULTIPLY: m_vp.Fit(); break;
    case VK_DIVIDE:                      m_vp.ZoomTo(1.0, cx, cy); break;
    case VK_LEFT:  m_vp.PanBy(stepX, 0); break;
    case VK_RIGHT: m_vp.PanBy(-stepX, 0); break;
    case VK_UP:    m_vp.PanBy(0, stepY); break;
    case VK_DOWN:  m_vp.PanBy(0, -stepY); break;
    default: return;
    }
    Zoomed();
}

LRESULT CALLBACK PreviewPane::Proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)cs->lpCreateParams);
        reinterpret_cast<PreviewPane*>(cs->lpCreateParams)->hwnd = hwnd;
    }
    auto* self = reinterpret_cast<PreviewPane*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (!self) return DefWindowProcW(hwnd, msg, wp, lp);
    if (msg == WM_NCDESTROY) {
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
        self->hwnd = nullptr;
        return DefWindowProcW(hwnd, msg, wp, lp);
    }
    try {
        return self->Handle(msg, wp, lp);
    } catch (...) {
        Settings::Log(L"preview: exception in message 0x%04X", msg);
        return DefWindowProcW(hwnd, msg, wp, lp);
    }
}

LRESULT PreviewPane::Handle(UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_PAINT: {
        PAINTSTRUCT ps;
        BeginPaint(hwnd, &ps);
        Render();
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_ERASEBKGND:
        return 1;
    case WM_SIZE: {
        const int w = LOWORD(lp), h = HIWORD(lp);
        if (m_rt) m_rt->Resize(D2D1::SizeU((UINT32)std::max(w, 1), (UINT32)std::max(h, 1)));
        m_vp.SetView(w, h);
        Invalidate();
        return 0;
    }
    case WM_TIMER:
        if (wp == kTimerBadge) {
            KillTimer(hwnd, kTimerBadge);
            m_zoomBadge = false;
            Invalidate();
        }
        return 0;
    case WM_DPICHANGED_AFTERPARENT:
        m_dpi = GetDpiForWindow(hwnd);
        if (!m_dpi) m_dpi = 96;
        m_checker.Reset();
        m_badgeFormat.Reset();
        m_msgFormat.Reset();
        Invalidate();
        return 0;

    // Pfeile und Zeichen selbst, Tab / Enter / Esc bleiben beim Dialog.
    case WM_GETDLGCODE:
        return DLGC_WANTARROWS | DLGC_WANTCHARS;
    case WM_SETFOCUS: case WM_KILLFOCUS:
        m_focus = msg == WM_SETFOCUS;
        Invalidate();
        return 0;
    case WM_KEYDOWN:
        OnKey((UINT)wp);
        return 0;
    case WM_CHAR:
        return 0;

    case WM_MOUSEWHEEL: {
        if (!m_px) return 0;
        POINT pt = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
        ScreenToClient(hwnd, &pt);
        m_wheelAccum += GET_WHEEL_DELTA_WPARAM(wp);
        const int steps = m_wheelAccum / WHEEL_DELTA;
        m_wheelAccum %= WHEEL_DELTA;
        if (steps) {
            m_vp.ZoomStep(steps, pt.x, pt.y);
            Zoomed();
        }
        return 0;
    }
    case WM_LBUTTONDOWN:
        SetFocus(hwnd);
        if (m_px && m_vp.CanPan()) {
            m_dragging = true;
            m_dragLast = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
            SetCapture(hwnd);
            SetCursor(LoadCursorW(nullptr, IDC_SIZEALL));
        }
        return 0;
    case WM_MOUSEMOVE:
        if (m_dragging) {
            const POINT pt = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
            m_vp.PanBy(pt.x - m_dragLast.x, pt.y - m_dragLast.y);
            m_dragLast = pt;
            Invalidate();
        }
        return 0;
    case WM_LBUTTONUP:
        if (m_dragging) ReleaseCapture();
        return 0;
    case WM_CAPTURECHANGED:
        m_dragging = false;
        UpdateCursor();
        return 0;
    case WM_LBUTTONDBLCLK:
        SetFocus(hwnd);
        if (!m_px) return 0;
        if (m_vp.IsFit() && m_vp.Scale() < 1.0) m_vp.ZoomTo(1.0, GET_X_LPARAM(lp), GET_Y_LPARAM(lp));
        else m_vp.Fit();
        Zoomed();
        return 0;
    case WM_SETCURSOR:
        if (LOWORD(lp) == HTCLIENT) {
            const wchar_t* id = m_dragging ? IDC_SIZEALL : (m_px && m_vp.CanPan()) ? IDC_HAND : IDC_ARROW;
            SetCursor(LoadCursorW(nullptr, id));
            return TRUE;
        }
        break;
    case WM_DESTROY:
        DiscardDevice();
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

// ── Dialog ───────────────────────────────────────────────────────────────────

// Formatschaltflächen in der Reihenfolge von enum Format
constexpr int kFormatCount = Converter::kFormatCount;
constexpr int kFormatCtl[kFormatCount] = { CTL_PNG, CTL_JPG, CTL_JP2, CTL_GIF };
constexpr const wchar_t* kFormatLabel[kFormatCount] = { L"&PNG", L"&JPG", L"JPEG &2000", L"&GIF" };

int Idx(Format f) { return (int)f; }

bool FormatForCtl(int id, Format& f)
{
    for (int i = 0; i < kFormatCount; ++i)
        if (kFormatCtl[i] == id) {
            f = (Format)i;
            return true;
        }
    return false;
}

class Dlg {
public:
    Dlg(HWND owner, ConvertSource src, int showFlags);
    ~Dlg();
    Dlg(const Dlg&) = delete;
    Dlg& operator=(const Dlg&) = delete;

    ConvertResult Run();
    static LRESULT CALLBACK Proc(HWND, UINT, WPARAM, LPARAM);

private:
    struct Job {
        Format fmt = Format::Png;
        int    quality = 0;   // 0 bei Formaten ohne Regler
        bool operator==(const Job& o) const { return fmt == o.fmt && quality == o.quality; }
    };
    struct Done {
        Job                  job;
        std::vector<uint8_t> bytes, preview;
        std::wstring         error;
        unsigned             ms = 0;
    };
    // Fertiges Ergebnis je Format: genau diese Bytes werden gespeichert.
    struct Result {
        int                  quality = -1;     // -1 = noch keins
        std::vector<uint8_t> bytes, preview;   // preview leer: Quellbild zeigen (PNG ist verlustfrei)
    };

    LRESULT Handle(UINT msg, WPARAM wp, LPARAM lp);
    bool Create();
    void CreateControls();
    void ApplyFont();
    void Layout();
    int  Px(int v) const { return MulDiv(v, (int)m_dpi, 96); }
    int  TextWidth(const std::wstring& s) const;
    void DrawSegment(const DRAWITEMSTRUCT* dis);
    LRESULT CtlColor(HDC dc, HWND ctl, bool edit);

    const Converter::FormatInfo& Fi() const { return Converter::Info(m_fmt); }
    bool Animated() const { return m_src.frameCount > 1; }
    int  WantedQuality(Format f) const { return Converter::Info(f).hasQuality ? m_quality[Idx(f)] : 0; }
    Job  Current() const { return Job{ m_fmt, WantedQuality(m_fmt) }; }
    bool Ready() const { return m_res[Idx(m_fmt)].quality == WantedQuality(m_fmt); }

    void SetFormat(Format f);
    void ShowQuality(int q);
    void SetQuality(int q, HWND from);
    void Request(bool debounce);
    void PostJob();
    void OnEncoded();
    void DropOtherResults();
    void ShowCurrent();
    void UpdateHint();
    void OnSave();
    void DoSave();
    std::wstring AskTarget();
    void Finish() { m_finished = true; }

    void WorkerMain();
    void StopWorker();

    HWND          m_owner;
    HWND          m_hwnd = nullptr;
    ConvertSource m_src;
    Palette       m_pal;   // Farben des Betrachters (Vorschau)
    bool          m_dark;
    bool          m_mayHaveAlpha;   // für die Hinweise: Standbild wirklich mit durchsichtigen Pixeln?
    COLORREF      m_bg, m_fg, m_fgDim, m_editBg, m_segFace, m_segBorder, m_accent, m_accentText;
    HBRUSH        m_bgBrush = nullptr, m_editBrush = nullptr;
    HFONT         m_font = nullptr;
    UINT          m_dpi = 96;
    bool          m_finished = false;
    bool          m_updating = false;   // Text/Regler werden gerade vom Programm gesetzt
    ConvertResult m_result;

    HWND m_lblFormat = nullptr, m_lblQuality = nullptr, m_track = nullptr, m_edit = nullptr, m_lblSize = nullptr,
         m_lblHint = nullptr, m_lblPreviewHint = nullptr, m_btnSave = nullptr, m_btnCancel = nullptr;
    HWND m_btnFmt[kFormatCount] = {};
    PreviewPane m_pane;

    Format       m_fmt = Format::Jpeg;
    int          m_quality[kFormatCount] = { 0, kDefaultQuality, kDefaultQuality, 0 };   // JPG, JPEG 2000
    bool         m_saveRequested = false;
    std::wstring m_error;   // Fehler bei den aktuellen Einstellungen
    Result       m_res[kFormatCount];

    // Kodier-Thread: immer nur der neueste Auftrag zählt.
    std::thread             m_thread;
    std::mutex              m_mx;
    std::condition_variable m_cv;
    std::optional<Job>      m_job;
    std::optional<Done>     m_done;
    bool                    m_quit = false;
};

Dlg::Dlg(HWND owner, ConvertSource src, int showFlags) : m_owner(owner), m_src(std::move(src))
{
    m_pal = Theme::Make(Theme::TcIsDark(showFlags));
    m_dark = m_pal.dark;
    if (m_dark) {
        m_bg = RGB(32, 32, 32);
        m_fg = RGB(242, 242, 242);
        m_fgDim = RGB(165, 165, 165);
        m_editBg = RGB(45, 45, 45);
        m_segFace = RGB(45, 45, 45);
        m_segBorder = RGB(80, 80, 80);
        m_accent = RGB(76, 194, 255);
        m_accentText = RGB(0, 0, 0);
    } else {
        m_bg = GetSysColor(COLOR_BTNFACE);
        m_fg = GetSysColor(COLOR_BTNTEXT);
        m_fgDim = RGB(96, 96, 96);
        m_editBg = GetSysColor(COLOR_WINDOW);
        m_segFace = RGB(253, 253, 253);
        m_segBorder = RGB(200, 200, 200);
        m_accent = RGB(0, 103, 192);
        m_accentText = RGB(255, 255, 255);
    }
    m_bgBrush = CreateSolidBrush(m_bg);
    m_editBrush = CreateSolidBrush(m_editBg);
    // Bei Animationen ist nur der aktuelle Frame bekannt: dann vorsichtshalber ja.
    m_mayHaveAlpha = m_src.hasAlpha &&
                     (m_src.frameCount > 1 ||
                      !Converter::IsOpaque(m_src.pixels.data(), m_src.width, m_src.height, (size_t)m_src.width * 4));

    // Unbekannter Wert in der ini: JPG
    m_fmt = Format::Jpeg;
    Converter::FormatFromKey(Settings::GetString(L"ConvertFormat", L"jpg"), m_fmt);
    m_quality[Idx(Format::Jpeg)] = std::clamp(Settings::GetInt(L"JpegQuality", kDefaultQuality), 1, 100);
    m_quality[Idx(Format::Jp2)] = std::clamp(Settings::GetInt(L"Jp2Quality", kDefaultQuality), 1, 100);
}

Dlg::~Dlg()
{
    StopWorker();
    if (m_hwnd && IsWindow(m_hwnd)) DestroyWindow(m_hwnd);
    if (m_font) DeleteObject(m_font);
    if (m_bgBrush) DeleteObject(m_bgBrush);
    if (m_editBrush) DeleteObject(m_editBrush);
}

bool Dlg::Create()
{
    // Größe und Lage: mittig über dem Lister, höchstens 92 % des Bildschirms.
    UINT dpi = m_owner ? GetDpiForWindow(m_owner) : 96;
    if (!dpi) dpi = 96;
    RECT ownerRc{ 0, 0, 800, 600 };
    if (m_owner) GetWindowRect(m_owner, &ownerRc);
    MONITORINFO mi{ sizeof(mi) };
    GetMonitorInfoW(MonitorFromRect(&ownerRc, MONITOR_DEFAULTTONEAREST), &mi);
    const RECT& wa = mi.rcWork;
    const int w = std::min(MulDiv(940, (int)dpi, 96), (int)((wa.right - wa.left) * 0.92));
    const int h = std::min(MulDiv(720, (int)dpi, 96), (int)((wa.bottom - wa.top) * 0.92));
    int x = (ownerRc.left + ownerRc.right - w) / 2, y = (ownerRc.top + ownerRc.bottom - h) / 2;
    x = std::clamp(x, (int)wa.left, std::max((int)wa.left, (int)wa.right - w));
    y = std::clamp(y, (int)wa.top, std::max((int)wa.top, (int)wa.bottom - h));

    const std::wstring title = Fmt(Tr(L"Convert – %1", L"Umwandeln – %1"), { FileName(m_src.path) });
    m_hwnd = CreateWindowExW(WS_EX_DLGMODALFRAME, kDlgClass, title.c_str(),
                             WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_THICKFRAME | WS_MAXIMIZEBOX | WS_CLIPCHILDREN,
                             x, y, w, h, m_owner, nullptr, g_hInst, this);
    if (!m_hwnd) return false;
    m_dpi = GetDpiForWindow(m_hwnd);
    if (!m_dpi) m_dpi = 96;
    const BOOL dark = m_dark ? TRUE : FALSE;
    DwmSetWindowAttribute(m_hwnd, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &dark, sizeof(dark));
    CreateControls();
    ApplyFont();
    Layout();
    return m_pane.hwnd != nullptr;
}

void Dlg::CreateControls()
{
    const auto make = [&](DWORD ex, const wchar_t* cls, const std::wstring& text, DWORD style, int id) {
        return CreateWindowExW(ex, cls, text.c_str(), WS_CHILD | WS_VISIBLE | style, 0, 0, 0, 0, m_hwnd,
                               (HMENU)(INT_PTR)id, g_hInst, nullptr);
    };
    // Reihenfolge = Tab-Reihenfolge
    m_lblFormat = make(0, L"STATIC", Tr(L"Format:", L"Format:"), SS_LEFT | SS_CENTERIMAGE | SS_NOPREFIX,
                       CTL_FORMAT_LABEL);
    // Formatwahl als Schaltflächen (selbst gezeichnet: lesbar auch im Darkmode)
    for (int i = 0; i < kFormatCount; ++i)
        m_btnFmt[i] = make(0, L"BUTTON", kFormatLabel[i], BS_OWNERDRAW | WS_TABSTOP | (i == 0 ? WS_GROUP : 0),
                           kFormatCtl[i]);
    m_lblQuality = make(0, L"STATIC", Tr(L"&Quality:", L"&Qualität:"), SS_LEFT | SS_CENTERIMAGE | WS_GROUP,
                        CTL_QUALITY_LABEL);
    m_track = make(0, TRACKBAR_CLASSW, L"", TBS_HORZ | TBS_NOTICKS | TBS_BOTH | WS_TABSTOP | WS_GROUP, CTL_QUALITY);
    SendMessageW(m_track, TBM_SETRANGE, FALSE, MAKELPARAM(1, 100));
    SendMessageW(m_track, TBM_SETPAGESIZE, 0, 10);
    SendMessageW(m_track, TBM_SETLINESIZE, 0, 1);
    m_edit = make(WS_EX_CLIENTEDGE, L"EDIT", L"", ES_NUMBER | ES_CENTER | ES_AUTOHSCROLL | WS_TABSTOP,
                  CTL_QUALITY_EDIT);
    SendMessageW(m_edit, EM_LIMITTEXT, 3, 0);
    ShowQuality(m_quality[Idx(Fi().hasQuality ? m_fmt : Format::Jpeg)]);
    m_lblSize = make(0, L"STATIC", L"", SS_LEFT | SS_NOPREFIX | SS_ENDELLIPSIS | WS_GROUP, CTL_SIZE);
    m_lblHint = make(0, L"STATIC", L"", SS_LEFT | SS_NOPREFIX, CTL_HINT);   // bricht um, bis zu zwei Zeilen
    m_pane.Create(m_hwnd, m_pal);
    m_lblPreviewHint = make(0, L"STATIC",
                            Tr(L"Preview: mouse wheel zooms · double-click: 100 % ↔ fit · drag to move",
                               L"Vorschau: Mausrad zoomt · Doppelklick: 100 % ↔ eingepasst · Ziehen verschiebt"),
                            SS_LEFT | SS_CENTERIMAGE | SS_NOPREFIX | SS_ENDELLIPSIS, CTL_PREVIEW_HINT);
    m_btnSave = make(0, L"BUTTON", Tr(L"&Save as …", L"&Speichern unter …"),
                     BS_DEFPUSHBUTTON | WS_TABSTOP | WS_GROUP, IDOK);
    m_btnCancel = make(0, L"BUTTON", Tr(L"Cancel", L"Abbrechen"), BS_PUSHBUTTON | WS_TABSTOP, IDCANCEL);

    if (m_dark) {
        SetWindowTheme(m_btnSave, L"DarkMode_Explorer", nullptr);
        SetWindowTheme(m_btnCancel, L"DarkMode_Explorer", nullptr);
        SetWindowTheme(m_edit, L"DarkMode_CFD", nullptr);
    }
}

void Dlg::ApplyFont()
{
    NONCLIENTMETRICSW ncm{};
    ncm.cbSize = sizeof(ncm);
    HFONT font = nullptr;
    if (SystemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0, m_dpi))
        font = CreateFontIndirectW(&ncm.lfMessageFont);
    if (!font) return;
    for (HWND c = GetWindow(m_hwnd, GW_CHILD); c; c = GetWindow(c, GW_HWNDNEXT))
        SendMessageW(c, WM_SETFONT, (WPARAM)font, TRUE);
    if (m_font) DeleteObject(m_font);
    m_font = font;
}

int Dlg::TextWidth(const std::wstring& s) const
{
    const std::wstring t = StripAmp(s);
    HDC dc = GetDC(m_hwnd);
    HGDIOBJ old = SelectObject(dc, m_font ? (HGDIOBJ)m_font : GetStockObject(DEFAULT_GUI_FONT));
    SIZE sz{};
    GetTextExtentPoint32W(dc, t.c_str(), (int)t.size(), &sz);
    SelectObject(dc, old);
    ReleaseDC(m_hwnd, dc);
    return sz.cx;
}

void Dlg::Layout()
{
    if (!m_hwnd || !m_lblHint) return;
    RECT rc;
    GetClientRect(m_hwnd, &rc);
    const int W = rc.right, H = rc.bottom;
    const int m = Px(12), gap = Px(8);
    const auto text = [](HWND h) {
        std::wstring s((size_t)GetWindowTextLengthW(h) + 1, L'\0');
        s.resize((size_t)GetWindowTextW(h, s.data(), (int)s.size()));
        return s;
    };
    int fontH = Px(16), hintH = 0;
    {
        HDC dc = GetDC(m_hwnd);
        HGDIOBJ old = SelectObject(dc, m_font ? (HGDIOBJ)m_font : GetStockObject(DEFAULT_GUI_FONT));
        TEXTMETRICW tm{};
        GetTextMetricsW(dc, &tm);
        fontH = tm.tmHeight;
        // Hinweis: so viele Zeilen wie nötig, höchstens zwei
        const std::wstring hint = text(m_lblHint);
        RECT hr{ 0, 0, std::max(1, W - 2 * m), 0 };
        DrawTextW(dc, hint.c_str(), -1, &hr, DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX);
        const int lines = std::clamp((int)((hr.bottom + fontH / 2) / std::max(fontH, 1)), 1, 2);
        hintH = lines * fontH;
        SelectObject(dc, old);
        ReleaseDC(m_hwnd, dc);
    }
    const int ctlH = std::max(Px(24), fontH + Px(10));
    const int labelW = std::max(TextWidth(text(m_lblFormat)), TextWidth(text(m_lblQuality))) + Px(4);
    const int x0 = m + labelW + gap;
    int y = m;

    // Format: gleich breite Schaltflächen, notfalls schmaler
    int segW = 0;
    for (HWND b : m_btnFmt) segW = std::max(segW, TextWidth(text(b)));
    segW += Px(32);
    const int segGap = Px(6);
    segW = std::max(Px(40), std::min(segW, (W - m - x0 - (kFormatCount - 1) * segGap) / kFormatCount));
    MoveWindow(m_lblFormat, m, y, labelW, ctlH, TRUE);
    for (int i = 0; i < kFormatCount; ++i) MoveWindow(m_btnFmt[i], x0 + i * (segW + segGap), y, segW, ctlH, TRUE);
    y += ctlH + gap;

    // Qualität: Regler und Zahl
    const int editW = Px(52), trackH = std::max(ctlH, Px(30));
    MoveWindow(m_lblQuality, m, y, labelW, trackH, TRUE);
    MoveWindow(m_track, x0 - Px(4), y, std::max(Px(60), W - m - editW - gap - (x0 - Px(4))), trackH, TRUE);
    MoveWindow(m_edit, W - m - editW, y + (trackH - ctlH) / 2, editW, ctlH, TRUE);
    y += trackH + gap;

    // Ergebnis und Hinweis
    const int lineH = fontH + Px(4);
    MoveWindow(m_lblSize, m, y, W - 2 * m, lineH, TRUE);
    y += lineH;
    MoveWindow(m_lblHint, m, y, W - 2 * m, hintH, TRUE);
    y += hintH + Px(4) + gap;

    // Unten: Hinweis zur Vorschau, Schaltflächen
    const int btnH = ctlH + Px(2);
    const int cancelW = std::max(Px(96), TextWidth(text(m_btnCancel)) + Px(32));
    const int saveW = std::max(Px(96), TextWidth(text(m_btnSave)) + Px(32));
    const int by = H - m - btnH;
    MoveWindow(m_btnCancel, W - m - cancelW, by, cancelW, btnH, TRUE);
    MoveWindow(m_btnSave, W - m - cancelW - gap - saveW, by, saveW, btnH, TRUE);
    MoveWindow(m_lblPreviewHint, m, by, std::max(0, W - m - cancelW - gap - saveW - gap - m), btnH, TRUE);

    // Vorschau dazwischen
    MoveWindow(m_pane.hwnd, m, y, std::max(Px(40), W - 2 * m), std::max(Px(40), by - gap - y), TRUE);
}

void Dlg::DrawSegment(const DRAWITEMSTRUCT* dis)
{
    const bool selected = (int)dis->CtlID == kFormatCtl[Idx(m_fmt)];
    HDC dc = dis->hDC;
    RECT r = dis->rcItem;
    FillRect(dc, &r, m_bgBrush);
    const COLORREF face = selected ? m_accent : m_segFace;
    HBRUSH brush = CreateSolidBrush(face);
    HPEN pen = CreatePen(PS_SOLID, 1, selected ? m_accent : m_segBorder);
    HGDIOBJ oldBrush = SelectObject(dc, brush), oldPen = SelectObject(dc, pen);
    const int radius = Px(8);
    RoundRect(dc, r.left, r.top, r.right, r.bottom, radius, radius);
    SelectObject(dc, oldBrush);
    SelectObject(dc, oldPen);
    DeleteObject(brush);
    DeleteObject(pen);

    wchar_t buf[128] = {};
    GetWindowTextW(dis->hwndItem, buf, 128);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, selected ? m_accentText : m_fg);
    HGDIOBJ oldFont = SelectObject(dc, m_font);
    UINT flags = DT_CENTER | DT_VCENTER | DT_SINGLELINE;
    if (dis->itemState & ODS_NOACCEL) flags |= DT_HIDEPREFIX;
    DrawTextW(dc, buf, -1, &r, flags);
    SelectObject(dc, oldFont);
    if ((dis->itemState & ODS_FOCUS) && !(dis->itemState & ODS_NOFOCUSRECT)) {
        RECT f = r;
        InflateRect(&f, -Px(3), -Px(3));
        SetTextColor(dc, selected ? m_accentText : m_fg);
        SetBkColor(dc, face);
        DrawFocusRect(dc, &f);
    }
}

LRESULT Dlg::CtlColor(HDC dc, HWND ctl, bool edit)
{
    const bool dim = ctl == m_lblHint || ctl == m_lblPreviewHint || !IsWindowEnabled(ctl) ||
                     (ctl == m_lblQuality && !Fi().hasQuality);
    SetTextColor(dc, dim ? m_fgDim : m_fg);
    SetBkColor(dc, edit ? m_editBg : m_bg);
    return (LRESULT)(edit ? m_editBrush : m_bgBrush);
}

// ── Einstellungen und Kodieren ───────────────────────────────────────────────

void Dlg::SetFormat(Format f)
{
    m_fmt = f;
    for (HWND b : m_btnFmt) InvalidateRect(b, nullptr, TRUE);
    const bool q = Fi().hasQuality;
    if (q) ShowQuality(m_quality[Idx(f)]);   // ohne Regler bleibt der letzte Wert grau stehen
    EnableWindow(m_track, q);
    EnableWindow(m_edit, q);
    InvalidateRect(m_lblQuality, nullptr, TRUE);
    UpdateHint();
    Request(false);
    DropOtherResults();   // erst nachdem die Vorschau umgeschaltet hat
}

// Regler und Zahl zeigen q, ohne eine Änderung auszulösen
void Dlg::ShowQuality(int q)
{
    m_updating = true;
    SendMessageW(m_track, TBM_SETPOS, TRUE, q);
    SetWindowTextW(m_edit, std::to_wstring(q).c_str());
    m_updating = false;
}

void Dlg::SetQuality(int q, HWND from)
{
    q = std::clamp(q, 1, 100);
    if (from != m_track) SendMessageW(m_track, TBM_SETPOS, TRUE, q);
    if (from != m_edit) {
        m_updating = true;
        SetWindowTextW(m_edit, std::to_wstring(q).c_str());
        m_updating = false;
    }
    if (!Fi().hasQuality || q == m_quality[Idx(m_fmt)]) return;
    m_quality[Idx(m_fmt)] = q;
    Request(true);
}

void Dlg::Request(bool debounce)
{
    m_error.clear();
    m_saveRequested = false;   // Einstellungen geändert: erst das neue Ergebnis ansehen
    KillTimer(m_hwnd, kTimerEncode);
    if (!Ready()) {
        if (debounce) SetTimer(m_hwnd, kTimerEncode, kDebounceMs, nullptr);
        else PostJob();
    }
    ShowCurrent();
}

void Dlg::PostJob()
{
    {
        std::lock_guard<std::mutex> lk(m_mx);
        m_job = Current();
    }
    m_cv.notify_one();
}

void Dlg::OnEncoded()
{
    std::optional<Done> d;
    {
        std::lock_guard<std::mutex> lk(m_mx);
        d.swap(m_done);
    }
    if (!d) return;
    const Format f = d->job.fmt;
    Settings::Log(L"convert %ls q=%d: %u bytes, %u ms %ls", Converter::Info(f).key, d->job.quality,
                  (unsigned)d->bytes.size(), d->ms, d->error.c_str());
    const bool current = d->job == Current();
    if (d->error.empty()) {
        // Auch ein überholtes Ergebnis behalten: die Vorschau zeigt es, bis
        // das neue fertig ist.
        Result& r = m_res[Idx(f)];
        r.quality = d->job.quality;
        r.bytes = std::move(d->bytes);
        r.preview = std::move(d->preview);
    } else if (current) {
        m_error = d->error;
        m_saveRequested = false;
    }
    // Die Vorschau zeigt womöglich den eben ersetzten Puffer: neu setzen.
    if (current || f == m_fmt) ShowCurrent();
    DropOtherResults();
    if (!current) return;   // veraltet: der neuere Auftrag läuft schon
    if (m_saveRequested) {
        m_saveRequested = false;
        if (Ready()) DoSave();
    }
}

// Sehr große Bilder: nur das Ergebnis des gewählten Formats behalten,
// sonst wird der Speicher (vor allem in 32 Bit) knapp.
void Dlg::DropOtherResults()
{
    if ((uint64_t)m_src.width * (uint64_t)m_src.height * 4 <= ((uint64_t)64 << 20)) return;
    for (int i = 0; i < kFormatCount; ++i)
        if (i != Idx(m_fmt)) m_res[i] = Result{};
}

// Vorschau, Größe und Zustand für die aktuellen Einstellungen anzeigen
void Dlg::ShowCurrent()
{
    const bool ready = Ready();
    const Result& r = m_res[Idx(m_fmt)];
    if (r.quality >= 0 && !r.preview.empty()) {
        // Bis das neue Ergebnis da ist, bleibt das vorige stehen.
        const bool alpha = m_fmt != Format::Jpeg && m_src.hasAlpha;
        m_pane.SetImage(r.preview.data(), m_src.width, m_src.height, alpha);
    } else {
        m_pane.SetImage(m_src.pixels.data(), m_src.width, m_src.height, m_src.hasAlpha);
    }
    m_pane.SetBusy(!ready && m_error.empty());

    std::wstring what = Fi().name;
    if (Fi().hasQuality) {
        const int q = m_quality[Idx(m_fmt)];
        what = m_fmt == Format::Jp2 && q >= 100
                   ? Fmt(Tr(L"%1, lossless", L"%1, verlustfrei"), { what })
                   : Fmt(Tr(L"%1, quality %2", L"%1, Qualität %2"), { what, std::to_wstring(q) });
    } else if (m_fmt == Format::Gif && Animated()) {
        what = Fmt(Tr(L"%1, %2 frames", L"%1, %2 Bilder"), { what, std::to_wstring(m_src.frameCount) });
    }
    std::wstring text;
    if (!m_error.empty())
        text = Fmt(Tr(L"%1: failed – %2", L"%1: fehlgeschlagen – %2"), { what, m_error });
    else if (!ready)
        text = Fmt(Tr(L"%1: calculating size …", L"%1: Größe wird berechnet …"), { what });
    else
        text = Fmt(Tr(L"%1: %2  ·  %4 file: %3", L"%1: %2  ·  %4-Datei: %3"),
                   { what, Converter::FormatBytes(r.bytes.size()), Converter::FormatBytes(m_src.fileData.size()),
                     Compound(ImageFile::KindName(m_src.kind)) });
    SetWindowTextW(m_lblSize, text.c_str());
}

void Dlg::UpdateHint()
{
    const bool alpha = m_mayHaveAlpha;
    std::wstring hint;
    switch (m_fmt) {
    case Format::Png:
        hint = alpha ? Tr(L"Lossless: pixels exactly as in the original, transparency included.",
                          L"Verlustfrei: Pixel exakt wie im Original, auch die Transparenz.")
                     : Tr(L"Lossless: pixels exactly as in the original.",
                          L"Verlustfrei: Pixel exakt wie im Original.");
        break;
    case Format::Jpeg:
        hint = alpha ? Tr(L"Transparent areas become white (JPG has no transparency).",
                          L"Durchsichtige Stellen werden weiß (JPG kennt keine Transparenz).")
                     : Tr(L"Lossy: the lower the quality, the smaller the file.",
                          L"Verlustbehaftet: je niedriger die Qualität, desto kleiner die Datei.");
        break;
    case Format::Jp2:
        hint = Tr(L"Quality 100 is lossless. Not every program opens JPEG 2000.",
                  L"Qualität 100 ist verlustfrei. Nicht jedes Programm öffnet JPEG 2000.");
        if (alpha) hint += Tr(L" Transparency is kept.", L" Transparenz bleibt erhalten.");
        break;
    case Format::Gif:
        hint = Tr(L"At most 256 colors per frame (gradients are dithered).",
                  L"Höchstens 256 Farben je Bild (Verläufe werden gerastert).");
        if (alpha)
            hint += Tr(L" A pixel is either fully transparent or opaque.",
                       L" Ein Pixel ist ganz durchsichtig oder deckend.");
        break;
    }
    if (Animated()) {
        hint += L"  ";
        hint += m_fmt == Format::Gif
                    ? Fmt(Tr(L"Animation: all %1 frames are saved.", L"Animation: Alle %1 Bilder werden gespeichert."),
                          { std::to_wstring(m_src.frameCount) })
                    : Fmt(Tr(L"Animation: frame %1 of %2 is saved.", L"Animation: Gespeichert wird Bild %1 von %2."),
                          { std::to_wstring(m_src.frameIndex + 1), std::to_wstring(m_src.frameCount) });
    }
    SetWindowTextW(m_lblHint, hint.c_str());
    Layout();   // der Hinweis kann eine oder zwei Zeilen brauchen
}

void Dlg::OnSave()
{
    if (!m_error.empty()) {
        MessageBeep(MB_ICONWARNING);
        return;
    }
    if (!Ready()) {
        // Speichern, sobald das Ergebnis fertig ist. Läuft der Auftrag schon,
        // ersetzt ihn der gleiche nicht (siehe WorkerMain).
        m_saveRequested = true;
        KillTimer(m_hwnd, kTimerEncode);
        PostJob();
        return;
    }
    DoSave();
}

std::wstring Dlg::AskTarget()
{
    const Converter::FormatInfo& fi = Fi();
    const std::wstring ext = fi.ext;
    const std::wstring name = SuggestedName(m_src.path, m_fmt);
    std::wstring dir = Folder(m_src.path);
    if (!dir.empty() && InTempFolder(dir)) dir.clear();   // Windows nimmt dann den zuletzt benutzten Ordner

    std::wstring filter = Fmt(Tr(L"%1 image (%2)", L"%1-Bild (%2)"), { Compound(fi.name), fi.patterns });
    filter += L'\0';
    filter += fi.patterns;
    filter += L'\0';
    std::vector<wchar_t> buf(32768, L'\0');
    std::copy(name.begin(), name.end(), buf.begin());
    const std::wstring title = Tr(L"Save as", L"Speichern unter");

    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = m_hwnd;
    ofn.lpstrFilter = filter.c_str();
    ofn.nFilterIndex = 1;
    ofn.lpstrFile = buf.data();
    ofn.nMaxFile = (DWORD)buf.size();
    ofn.lpstrInitialDir = dir.empty() ? nullptr : dir.c_str();
    ofn.lpstrTitle = title.c_str();
    ofn.lpstrDefExt = ext.c_str();
    ofn.Flags = OFN_EXPLORER | OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR | OFN_HIDEREADONLY;
    if (!GetSaveFileNameW(&ofn)) return {};
    std::wstring path = buf.data();
    // Nur vollständige Pfade: bricht ein WM_QUIT den Dialog ab, liefert er
    // womöglich einen bloßen Dateinamen (der landete im aktuellen Ordner).
    const bool absolute = (path.size() > 2 && path[1] == L':' && (path[2] == L'\\' || path[2] == L'/')) ||
                          path.compare(0, 2, L"\\\\") == 0;
    if (!absolute) {
        Settings::Log(L"save dialog returned no full path: %ls", path.c_str());
        return {};
    }

    // Nie die Quelldatei überschreiben
    wchar_t full1[MAX_PATH * 4] = {}, full2[MAX_PATH * 4] = {};
    GetFullPathNameW(path.c_str(), MAX_PATH * 4, full1, nullptr);
    GetFullPathNameW(m_src.path.c_str(), MAX_PATH * 4, full2, nullptr);
    if (_wcsicmp(full1, full2) == 0) {
        MessageBoxW(m_hwnd, Tr(L"The original file itself cannot be overwritten. Please choose another name.",
                               L"Die Originaldatei selbst lässt sich nicht überschreiben. Bitte einen anderen Namen wählen."),
                    L"WebpTC", MB_OK | MB_ICONWARNING);
        return {};
    }
    // Endung passend zum Format?
    const size_t dot = path.find_last_of(L'.'), slash = path.find_last_of(L"\\/");
    const std::wstring given = dot != std::wstring::npos && (slash == std::wstring::npos || dot > slash)
                                   ? path.substr(dot + 1) : std::wstring();
    if (!Converter::ExtensionFits(m_fmt, given)) {
        const std::wstring q = Fmt(Tr(L"The file name does not end in .%1, but the image is saved as %2.\n\nSave anyway?",
                                      L"Der Dateiname endet nicht auf .%1, das Bild wird aber als %2 gespeichert.\n\n"
                                      L"Trotzdem speichern?"),
                                   { ext, fi.name });
        if (MessageBoxW(m_hwnd, q.c_str(), L"WebpTC", MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) != IDYES) return {};
    }
    return path;
}

void Dlg::DoSave()
{
    const std::wstring path = AskTarget();
    if (path.empty()) return;
    const std::vector<uint8_t>& bytes = m_res[Idx(m_fmt)].bytes;
    std::wstring error;
    if (!Converter::WriteFileReplacing(path, bytes, error)) {
        const std::wstring msg = Fmt(Tr(L"%1 could not be saved:\n%2", L"%1 ließ sich nicht speichern:\n%2"),
                                     { FileName(path), error });
        MessageBoxW(m_hwnd, msg.c_str(), L"WebpTC", MB_OK | MB_ICONERROR);
        return;
    }
    Settings::Log(L"saved %ls (%u bytes)", path.c_str(), (unsigned)bytes.size());
    Settings::SetString(L"ConvertFormat", Fi().key);
    Settings::SetInt(L"JpegQuality", m_quality[Idx(Format::Jpeg)]);
    Settings::SetInt(L"Jp2Quality", m_quality[Idx(Format::Jp2)]);
    m_result.saved = true;
    m_result.path = path;
    m_result.bytes = bytes.size();
    Finish();
}

void Dlg::WorkerMain()
{
    Converter::ComScope com(true);
    // Für PNG und JPEG 2000: Pixel mit nicht vormultipliziertem Alpha (einmal ermittelt)
    enum class Straight { Unknown, Opaque, Decoded, Failed } straight = Straight::Unknown;
    std::vector<uint8_t> straightPx;
    std::wstring straightError;
    const auto needStraight = [&](std::wstring& error) {
        if (straight == Straight::Unknown) {
            const int w = m_src.width, h = m_src.height;
            if (!m_src.hasAlpha || Converter::IsOpaque(m_src.pixels.data(), w, h, (size_t)w * 4)) {
                straight = Straight::Opaque;   // ohne Alpha sind beide Formen gleich
            } else {
                int sw = 0, sh = 0;
                if (ImageFile::DecodeStraight(m_src.fileData, m_src.frameIndex, straightPx, sw, sh, straightError) &&
                    sw == w && sh == h) {
                    straight = Straight::Decoded;
                } else {
                    straight = Straight::Failed;
                    if (straightError.empty())
                        straightError = Tr(L"The file has changed", L"Die Datei hat sich geändert");
                }
            }
        }
        if (straight == Straight::Failed) error = straightError;
        return straight != Straight::Failed;
    };
    // Ist der Auftrag überholt? (Ein gleicher neuer Auftrag zählt nicht.)
    const auto superseded = [this](const Job& job) {
        std::lock_guard<std::mutex> lk(m_mx);
        return m_quit || (m_job.has_value() && !(*m_job == job));
    };

    for (;;) {
        Job job{};
        {
            std::unique_lock<std::mutex> lk(m_mx);
            m_cv.wait(lk, [this] { return m_quit || m_job.has_value(); });
            if (m_quit) return;
            job = *m_job;
            m_job.reset();
        }
        Done d;
        d.job = job;
        bool cancelled = false;
        const ULONGLONG start = GetTickCount64();
        try {
            const int w = m_src.width, h = m_src.height;
            const size_t stride = (size_t)w * 4;
            // Vorschau dekodiert? Erst nach dem Dekodieren aufrufen (pw/ph).
            int pw = 0, ph = 0;
            const auto checkPreview = [&](bool ok) {
                if (ok && (pw != w || ph != h)) {
                    ok = false;
                    d.error = Tr(L"Unexpected image size", L"Unerwartete Bildgröße");
                }
                if (!ok) {
                    d.bytes.clear();
                    d.preview.clear();
                }
            };
            switch (job.fmt) {
            case Format::Jpeg:
                if (Converter::EncodeJpeg(m_src.pixels.data(), w, h, stride, job.quality, d.bytes, d.error))
                    checkPreview(Converter::Decode(d.bytes, true, d.preview, pw, ph, d.error));
                break;
            case Format::Png:
                if (needStraight(d.error)) {
                    const bool opaque = straight == Straight::Opaque;
                    Converter::EncodePng(opaque ? m_src.pixels.data() : straightPx.data(), w, h, stride, opaque,
                                         d.bytes, d.error);
                }
                break;
            case Format::Jp2:
                if (needStraight(d.error)) {
                    const bool opaque = straight == Straight::Opaque;
                    if (Converter::EncodeJp2(opaque ? m_src.pixels.data() : straightPx.data(), w, h, stride, opaque,
                                             job.quality, d.bytes, d.error))
                        checkPreview(Converter::DecodeJp2(d.bytes, true, d.preview, pw, ph, d.error));
                }
                break;
            case Format::Gif:
                // Alle Frames einer Animation; neue Einstellungen brechen ab.
                if (Converter::EncodeGifFromFile(m_src.fileData, [&] { return superseded(job); }, d.bytes, d.error)) {
                    const unsigned frame = Animated() ? (unsigned)m_src.frameIndex : 0u;
                    checkPreview(Converter::Decode(d.bytes, true, d.preview, pw, ph, d.error, frame));
                } else if (d.error.empty()) {
                    cancelled = true;
                }
                break;
            }
        } catch (const std::bad_alloc&) {
            d.bytes.clear();
            d.preview.clear();
            d.error = Tr(L"Not enough memory", L"Nicht genug Speicher");
        } catch (...) {
            d.bytes.clear();
            d.preview.clear();
            d.error = Tr(L"Unexpected error", L"Unerwarteter Fehler");
        }
        if (cancelled) continue;
        if (d.error.empty() && d.bytes.empty()) d.error = Tr(L"Unexpected error", L"Unerwarteter Fehler");
        d.ms = (unsigned)(GetTickCount64() - start);
        {
            std::lock_guard<std::mutex> lk(m_mx);
            if (m_quit) return;
            if (m_job && *m_job == job) m_job.reset();   // derselbe Auftrag kam erneut: ist erledigt
            m_done = std::move(d);
        }
        PostMessageW(m_hwnd, WM_APP_ENCODED, 0, 0);
    }
}

void Dlg::StopWorker()
{
    {
        std::lock_guard<std::mutex> lk(m_mx);
        m_quit = true;
    }
    m_cv.notify_all();
    if (m_thread.joinable()) {
        // Ein laufender Auftrag lässt sich nur beim GIF zwischen zwei Bildern
        // abbrechen; bei sehr großen Bildern kann das kurz dauern.
        HCURSOR old = SetCursor(LoadCursorW(nullptr, IDC_WAIT));
        m_thread.join();
        SetCursor(old);
    }
}

ConvertResult Dlg::Run()
{
    if (!Create()) return {};
    m_thread = std::thread(&Dlg::WorkerMain, this);

    // Lister bzw. TC sperren; auch bei einer Ausnahme wieder freigeben (vor
    // dem Zerstören des Dialogs im Destruktor).
    struct OwnerLock {
        HWND h;
        bool locked;
        ~OwnerLock() { Release(); }
        void Release()
        {
            if (locked && IsWindow(h)) EnableWindow(h, TRUE);
            locked = false;
        }
    } ownerLock{ m_owner, m_owner && IsWindowEnabled(m_owner) };
    if (ownerLock.locked) EnableWindow(m_owner, FALSE);
    SetFormat(m_fmt);
    ShowWindow(m_hwnd, SW_SHOW);
    SetFocus(Fi().hasQuality ? m_track : m_btnFmt[Idx(m_fmt)]);

    MSG msg;
    while (!m_finished) {
        const BOOL r = GetMessageW(&msg, nullptr, 0, 0);
        if (r == 0) {
            PostQuitMessage((int)msg.wParam);   // für die äußere Schleife (TC beendet sich)
            break;
        }
        if (r == -1) break;
        if (!IsWindow(m_hwnd) || !IsDialogMessageW(m_hwnd, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
    StopWorker();
    // Erst den Lister wieder freigeben, dann schließen: sonst springt Windows
    // zu einem anderen Programm.
    ownerLock.Release();
    if (IsWindow(m_hwnd)) DestroyWindow(m_hwnd);
    m_hwnd = nullptr;
    return m_result;
}

LRESULT CALLBACK Dlg::Proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)cs->lpCreateParams);
        reinterpret_cast<Dlg*>(cs->lpCreateParams)->m_hwnd = hwnd;
    }
    auto* self = reinterpret_cast<Dlg*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (!self) return DefWindowProcW(hwnd, msg, wp, lp);
    if (msg == WM_NCDESTROY) {
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
        self->m_finished = true;
        return DefWindowProcW(hwnd, msg, wp, lp);
    }
    try {
        return self->Handle(msg, wp, lp);
    } catch (...) {
        Settings::Log(L"convert dialog: exception in message 0x%04X", msg);
        return DefWindowProcW(hwnd, msg, wp, lp);
    }
}

LRESULT Dlg::Handle(UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_COMMAND: {
        const int id = LOWORD(wp), code = HIWORD(wp);
        Format f = Format::Png;
        if (FormatForCtl(id, f)) {
            if (code == BN_CLICKED && f != m_fmt) SetFormat(f);
            return 0;
        }
        switch (id) {
        case IDOK:     OnSave(); return 0;
        case IDCANCEL: Finish(); return 0;
        case CTL_QUALITY_EDIT:
            if (code == EN_CHANGE && !m_updating) {
                wchar_t buf[8] = {};
                GetWindowTextW(m_edit, buf, 8);
                const int q = _wtoi(buf);
                if (q >= 1 && q <= 100) SetQuality(q, m_edit);
            } else if (code == EN_KILLFOCUS && Fi().hasQuality) {
                SetQuality(m_quality[Idx(m_fmt)], nullptr);   // ungültige Eingabe zurücksetzen
            }
            return 0;
        }
        break;
    }
    case WM_HSCROLL:
        if ((HWND)lp == m_track && !m_updating) SetQuality((int)SendMessageW(m_track, TBM_GETPOS, 0, 0), m_track);
        return 0;
    case DM_GETDEFID:
        return MAKELRESULT(IDOK, DC_HASDEFID);
    case WM_TIMER:
        if (wp == kTimerEncode) {
            KillTimer(m_hwnd, kTimerEncode);
            PostJob();
        }
        return 0;
    case WM_APP_ENCODED:
        OnEncoded();
        return 0;

    case WM_DRAWITEM: {
        const auto* dis = reinterpret_cast<const DRAWITEMSTRUCT*>(lp);
        Format f = Format::Png;
        if (FormatForCtl((int)dis->CtlID, f)) {
            DrawSegment(dis);
            return TRUE;
        }
        break;
    }
    case WM_CTLCOLORSTATIC:
        return CtlColor((HDC)wp, (HWND)lp, false);
    case WM_CTLCOLOREDIT:
        return CtlColor((HDC)wp, (HWND)lp, true);
    case WM_CTLCOLORBTN:
        return (LRESULT)m_bgBrush;
    case WM_ERASEBKGND: {
        RECT rc;
        GetClientRect(m_hwnd, &rc);
        FillRect((HDC)wp, &rc, m_bgBrush);
        return 1;
    }

    case WM_SIZE:
        Layout();
        return 0;
    case WM_GETMINMAXINFO: {
        auto* mmi = reinterpret_cast<MINMAXINFO*>(lp);
        mmi->ptMinTrackSize = { Px(600), Px(440) };
        return 0;
    }
    case WM_DPICHANGED: {
        m_dpi = HIWORD(wp);
        ApplyFont();
        const RECT* r = reinterpret_cast<const RECT*>(lp);
        SetWindowPos(m_hwnd, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top,
                     SWP_NOZORDER | SWP_NOACTIVATE);
        Layout();
        return 0;
    }
    case WM_MOUSEWHEEL: {
        // Rad über der Vorschau gehört ihr, auch wenn der Fokus woanders ist.
        POINT pt = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
        if (m_pane.hwnd && WindowFromPoint(pt) == m_pane.hwnd) SendMessageW(m_pane.hwnd, WM_MOUSEWHEEL, wp, lp);
        return 0;
    }
    case WM_CLOSE:
        Finish();
        return 0;
    }
    return DefWindowProcW(m_hwnd, msg, wp, lp);
}

} // namespace

namespace ConvertDialog {

bool RegisterClasses(HINSTANCE hInst)
{
    WNDCLASSEXW wc{ sizeof(wc) };
    wc.lpfnWndProc = Dlg::Proc;
    wc.hInstance = hInst;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = kDlgClass;
    bool ok = RegisterClassExW(&wc) || GetLastError() == ERROR_CLASS_ALREADY_EXISTS;

    WNDCLASSEXW pc{ sizeof(pc) };
    pc.style = CS_DBLCLKS;
    pc.lpfnWndProc = PreviewPane::Proc;
    pc.hInstance = hInst;
    pc.hCursor = nullptr;   // WM_SETCURSOR
    pc.lpszClassName = kPaneClass;
    ok = (RegisterClassExW(&pc) || GetLastError() == ERROR_CLASS_ALREADY_EXISTS) && ok;
    return ok;
}

void UnregisterClasses(HINSTANCE hInst)
{
    UnregisterClassW(kDlgClass, hInst);
    UnregisterClassW(kPaneClass, hInst);
}

ConvertResult Run(HWND owner, ConvertSource src, int showFlags)
{
    INITCOMMONCONTROLSEX icc{ sizeof(icc), ICC_BAR_CLASSES | ICC_STANDARD_CLASSES };
    InitCommonControlsEx(&icc);
    if (src.width <= 0 || src.height <= 0 || src.pixels.size() < (size_t)src.width * src.height * 4) return {};
    Dlg dlg(owner, std::move(src), showFlags);
    return dlg.Run();
}

} // namespace ConvertDialog
