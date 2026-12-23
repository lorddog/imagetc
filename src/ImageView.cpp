/**
 * WebpTC — Total Commander WLX plugin for viewing WebP images.
 *
 * Copyright (c) 2026 LordDog
 * Open source — feel free to use, modify, and distribute.
 * Credits are appreciated but not required.
 */
#include "ImageView.h"
#include "ConvertDialog.h"
#include "Converter.h"
#include "D2DUtil.h"
#include "FolderNav.h"
#include "Lang.h"
#include "Settings.h"
#include "listplug.h"
#include <windowsx.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>

extern HINSTANCE g_hInst;

using D2DUtil::PercentText;
using D2DUtil::ToColor;
using Lang::Fmt;
using Lang::Tr;

namespace {

constexpr wchar_t CLASS_NAME[] = L"WebpTCImageView";
constexpr UINT_PTR kTimerAnim = 1;
constexpr UINT_PTR kTimerOsd = 2;
constexpr UINT_PTR kTimerNavOsd = 3;
constexpr UINT     kOsdMs = 1500;
constexpr UINT     kNavOsdMs = 2000;

std::wstring FileName(const std::wstring& path)
{
    const size_t slash = path.find_last_of(L"\\/");
    return slash == std::wstring::npos ? path : path.substr(slash + 1);
}

} // namespace

// ── Fensterklasse ────────────────────────────────────────────────────────────

bool ImageView::RegisterWindowClass(HINSTANCE hInst)
{
    WNDCLASSEXW wc{ sizeof(wc) };
    wc.style = CS_DBLCLKS;
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInst;
    wc.hCursor = nullptr;   // WM_SETCURSOR
    wc.lpszClassName = CLASS_NAME;
    return RegisterClassExW(&wc) || GetLastError() == ERROR_CLASS_ALREADY_EXISTS;
}

void ImageView::UnregisterWindowClass(HINSTANCE hInst)
{
    UnregisterClassW(CLASS_NAME, hInst);
}

ImageView::ImageView(HWND parent, int showFlags) : m_parent(parent), m_showFlags(showFlags)
{
    // In der Schnellansicht (Strg+Q) hängt das Plugin direkt im TC-Hauptfenster.
    wchar_t cls[64] = {};
    GetClassNameW(GetAncestor(parent, GA_ROOT), cls, 64);
    m_quickView = wcscmp(cls, L"TTOTAL_CMD") == 0;

    if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, m_factory.GetAddressOf()))) return;
    if (FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                   reinterpret_cast<IUnknown**>(m_dwrite.GetAddressOf()))))
        return;
    m_pal = Theme::Make(Theme::TcIsDark(showFlags));

    RECT rc;
    GetClientRect(parent, &rc);
    m_hwnd = CreateWindowExW(0, CLASS_NAME, nullptr, WS_CHILD | WS_CLIPCHILDREN | WS_TABSTOP,
                             0, 0, rc.right, rc.bottom, parent, nullptr, g_hInst, this);
    if (!m_hwnd) return;
    m_dpi = GetDpiForWindow(m_hwnd);
    if (!m_dpi) m_dpi = 96;
    GetClientRect(m_hwnd, &rc);
    m_vp.SetView(rc.right, rc.bottom);
}

ImageView::~ImageView()
{
    if (m_hwnd) {
        StopAnimation();
        SetWindowLongPtrW(m_hwnd, GWLP_USERDATA, 0);
        DestroyWindow(m_hwnd);
    }
}

std::unique_ptr<ImageView> ImageView::Create(HWND parent, const std::wstring& path, int showFlags)
{
    ImageFile::Status status = ImageFile::Status::Error;
    std::wstring error;
    auto img = ImageFile::LoadFile(path, status, error);
    Settings::Log(L"load %ls: status %d %ls", path.c_str(), (int)status, error.c_str());
    if (status == ImageFile::Status::Unsupported) return nullptr;

    std::unique_ptr<ImageView> v(new ImageView(parent, showFlags));
    if (!v->m_hwnd) return nullptr;
    v->SetImage(std::move(img), path, error);
    ShowWindow(v->m_hwnd, SW_SHOW);
    return v;
}

bool ImageView::LoadNext(const std::wstring& path, int showFlags)
{
    ImageFile::Status status = ImageFile::Status::Error;
    std::wstring error;
    auto img = ImageFile::LoadFile(path, status, error);
    Settings::Log(L"next %ls: status %d %ls", path.c_str(), (int)status, error.c_str());
    if (status == ImageFile::Status::Unsupported) return false;
    m_showFlags = showFlags;
    ApplyTheme();
    SetImage(std::move(img), path, error);
    return true;
}

void ImageView::SetImage(std::unique_ptr<ImageFile> img, const std::wstring& path, const std::wstring& error)
{
    StopAnimation();
    m_bitmap.Reset();
    m_img = std::move(img);
    m_path = path;
    m_error = error;
    m_renderError.clear();
    m_osd.clear();
    m_navOsd.clear();
    KillTimer(m_hwnd, kTimerOsd);
    KillTimer(m_hwnd, kTimerNavOsd);
    if (m_img) {
        m_vp.SetImage(m_img->Width(), m_img->Height());
        Settings::Log(L"image %dx%d alpha=%d frames=%d loops=%d", m_img->Width(), m_img->Height(),
                      (int)m_img->HasAlpha(), m_img->FrameCount(), m_img->LoopCount());
    } else {
        m_vp.SetImage(0, 0);
    }
    StartAnimation();
    UpdateCursor();
    InvalidateRect(m_hwnd, nullptr, FALSE);
    if (m_img && m_img->Incomplete())
        ShowOsd(Tr(L"The file is incomplete – showing the readable part",
                   L"Die Datei ist unvollständig – gezeigt wird der lesbare Teil"));
}

void ImageView::NewParams(int showFlags)
{
    m_showFlags = showFlags;
    ApplyTheme();
}

void ImageView::ApplyTheme()
{
    m_pal = Theme::Make(Theme::TcIsDark(m_showFlags));
    m_checker.Reset();
    InvalidateRect(m_hwnd, nullptr, FALSE);
}

// ── Direct2D ─────────────────────────────────────────────────────────────────

bool ImageView::CreateDeviceResources()
{
    if (m_rt) return true;
    RECT rc;
    GetClientRect(m_hwnd, &rc);
    // 96 dpi: 1 DIP = 1 Pixel, wie GetClientRect und die Mauskoordinaten.
    const D2D1_RENDER_TARGET_PROPERTIES props = D2D1::RenderTargetProperties(
        D2D1_RENDER_TARGET_TYPE_DEFAULT, D2D1::PixelFormat(), 96.0f, 96.0f);
    const D2D1_HWND_RENDER_TARGET_PROPERTIES hwndProps = D2D1::HwndRenderTargetProperties(
        m_hwnd, D2D1::SizeU((UINT32)std::max<LONG>(rc.right, 1), (UINT32)std::max<LONG>(rc.bottom, 1)));
    if (FAILED(m_factory->CreateHwndRenderTarget(props, hwndProps, m_rt.GetAddressOf()))) return false;
    m_rt.As(&m_dc);   // fehlt nur vor Windows 8: dann einfache lineare Skalierung
    if (FAILED(m_rt->CreateSolidColorBrush(ToColor(m_pal.fg), m_brush.GetAddressOf()))) {
        DiscardDeviceResources();
        return false;
    }
    Settings::Log(L"render target %ux%u, device context %ls, max bitmap %u", (unsigned)rc.right,
                  (unsigned)rc.bottom, m_dc ? L"yes" : L"no", m_rt->GetMaximumBitmapSize());
    return true;
}

void ImageView::DiscardDeviceResources()
{
    m_bitmap.Reset();
    m_checker.Reset();
    m_brush.Reset();
    m_dc.Reset();
    m_rt.Reset();
}

bool ImageView::EnsureBitmap()
{
    if (!m_img || !m_img->Pixels()) return false;
    // Verkleinerte Bitmap (Bild größer als die Grafikkarte erlaubt): neu berechnen
    if (m_bitmap && m_bitmapDirty && m_bitmapFactor > 1) m_bitmap.Reset();
    if (m_bitmap) {
        if (m_bitmapDirty) {
            m_bitmap->CopyFromMemory(nullptr, m_img->Pixels(), (UINT32)m_img->Stride());
            m_bitmapDirty = false;
        }
        return true;
    }
    if (!m_renderError.empty()) return false;
    const HRESULT hr = D2DUtil::CreateFittedBitmap(m_rt.Get(), m_img->Pixels(), m_img->Width(), m_img->Height(),
                                                   m_bitmapFactor, m_bitmap.GetAddressOf());
    if (FAILED(hr)) {
        Settings::Log(L"CreateBitmap failed 0x%08X", (unsigned)hr);
        if (hr == E_OUTOFMEMORY)
            m_renderError = Tr(L"Not enough memory to display this image.",
                               L"Nicht genug Speicher, um dieses Bild anzuzeigen.");
        else if (hr != D2DERR_RECREATE_TARGET)
            m_renderError = Tr(L"Not enough graphics memory for this image.",
                               L"Nicht genug Grafikspeicher für dieses Bild.");
        return false;
    }
    if (m_bitmapFactor > 1)
        Settings::Log(L"bitmap reduced by factor %d (max %u)", m_bitmapFactor, m_rt->GetMaximumBitmapSize());
    m_bitmapDirty = false;
    return true;
}

void ImageView::EnsureChecker()
{
    if (m_checker || !m_rt) return;
    D2DUtil::MakeChecker(m_rt.Get(), m_pal.checkA, m_pal.checkB, std::max(Px(8), 2), m_checker);
}

void ImageView::EnsureTextFormats()
{
    if (m_msgFormat && m_osdFormat) return;
    const float msgSize = 10.0f * m_dpi / 72.0f, osdSize = 9.0f * m_dpi / 72.0f;
    if (!m_msgFormat &&
        SUCCEEDED(m_dwrite->CreateTextFormat(L"Segoe UI", nullptr, DWRITE_FONT_WEIGHT_NORMAL,
                                             DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, msgSize,
                                             L"", m_msgFormat.GetAddressOf()))) {
        m_msgFormat->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        m_msgFormat->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    }
    if (!m_osdFormat)
        m_dwrite->CreateTextFormat(L"Segoe UI", nullptr, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_FONT_STYLE_NORMAL,
                                   DWRITE_FONT_STRETCH_NORMAL, osdSize, L"", m_osdFormat.GetAddressOf());
}

void ImageView::Render()
{
    if (!CreateDeviceResources()) return;
    EnsureChecker();
    EnsureTextFormats();

    m_rt->BeginDraw();
    m_rt->SetTransform(D2D1::Matrix3x2F::Identity());
    m_rt->Clear(ToColor(m_pal.bg));
    if (m_img && EnsureBitmap()) {
        DrawImage();
    } else if (m_rt) {
        std::wstring reason = !m_error.empty() ? m_error : m_renderError;
        if (!reason.empty())
            DrawMessage(Fmt(Tr(L"%1 cannot be displayed:\n%2", L"%1 lässt sich nicht anzeigen:\n%2"),
                            { FileName(m_path), reason }));
    }
    DrawOsd(m_osd, false);
    DrawOsd(m_navOsd, true);
    const HRESULT hr = m_rt->EndDraw();
    if (hr == D2DERR_RECREATE_TARGET) {
        Settings::Log(L"device lost, recreating");
        DiscardDeviceResources();
        InvalidateRect(m_hwnd, nullptr, FALSE);
    }
}

void ImageView::DrawImage()
{
    const double s = m_vp.Scale();
    // Ganze Pixel: bei 100 % wird das Bild 1:1 kopiert, ohne Unschärfe.
    const float x = (float)std::round(m_vp.OffsetX()), y = (float)std::round(m_vp.OffsetY());
    const D2D1_RECT_F dest = { x, y, x + (float)(m_img->Width() * s), y + (float)(m_img->Height() * s) };
    if (m_img->HasAlpha() && m_checker) m_rt->FillRectangle(dest, m_checker.Get());
    D2DUtil::DrawScaled(m_rt.Get(), m_dc.Get(), m_bitmap.Get(), dest, s, m_bitmapFactor);
}

void ImageView::DrawMessage(const std::wstring& text)
{
    if (!m_msgFormat || !m_brush) return;
    const D2D1_SIZE_F size = m_rt->GetSize();
    const float margin = (float)Px(16);
    const D2D1_RECT_F rc = { margin, margin, std::max(margin, size.width - margin),
                             std::max(margin, size.height - margin) };
    m_brush->SetColor(ToColor(m_pal.fg));
    m_rt->DrawText(text.c_str(), (UINT32)text.size(), m_msgFormat.Get(), rc, m_brush.Get());
}

// Halbdurchsichtiges Kästchen mit Text: unten rechts (Zoom, Kopieren …) oder
// oben links (Blättern im Ordner)
void ImageView::DrawOsd(const std::wstring& text, bool topLeft)
{
    if (text.empty() || !m_osdFormat || !m_brush) return;
    const D2D1_SIZE_F size = m_rt->GetSize();
    ComPtr<IDWriteTextLayout> layout;
    if (FAILED(m_dwrite->CreateTextLayout(text.c_str(), (UINT32)text.size(), m_osdFormat.Get(), size.width,
                                          size.height, layout.GetAddressOf())))
        return;
    DWRITE_TEXT_METRICS tm{};
    layout->GetMetrics(&tm);
    const float padX = (float)Px(10), padY = (float)Px(5), margin = (float)Px(12);
    const float w = tm.width + 2 * padX, h = tm.height + 2 * padY;
    const float left = topLeft ? margin : std::max(0.0f, size.width - margin - w);
    const float top = topLeft ? margin : std::max(0.0f, size.height - margin - h);
    const D2D1_ROUNDED_RECT box = { { left, top, left + w, top + h }, (float)Px(4), (float)Px(4) };
    m_brush->SetColor(D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.68f));
    m_rt->FillRoundedRectangle(box, m_brush.Get());
    m_brush->SetColor(D2D1::ColorF(1.0f, 1.0f, 1.0f, 1.0f));
    m_rt->DrawTextLayout(D2D1::Point2F(left + padX, top + padY), layout.Get(), m_brush.Get());
}

// ── Bedienung ────────────────────────────────────────────────────────────────

void ImageView::ZoomStepAt(int steps, double x, double y)
{
    if (!m_img) return;
    m_vp.ZoomStep(steps, x, y);
    ShowZoomOsd();
    UpdateCursor();
    InvalidateRect(m_hwnd, nullptr, FALSE);
}

void ImageView::ZoomToAt(double scale, double x, double y)
{
    if (!m_img) return;
    m_vp.ZoomTo(scale, x, y);
    ShowZoomOsd();
    UpdateCursor();
    InvalidateRect(m_hwnd, nullptr, FALSE);
}

void ImageView::FitToWindow()
{
    if (!m_img) return;
    m_vp.Fit();
    ShowZoomOsd();
    UpdateCursor();
    InvalidateRect(m_hwnd, nullptr, FALSE);
}

void ImageView::PanKey(int dx, int dy)
{
    const int stepX = std::max(Px(32), m_vp.ViewWidth() / 10), stepY = std::max(Px(32), m_vp.ViewHeight() / 10);
    m_vp.PanBy(-dx * stepX, -dy * stepY);
    InvalidateRect(m_hwnd, nullptr, FALSE);
}

// Nächstes (dir > 0) bzw. vorheriges Bild im Ordner der gezeigten Datei. Am
// Ende geht es vorn weiter und umgekehrt, mit kurzem Hinweis oben links.
// Dateien, die nur wie ein Bild heißen, werden übersprungen; beschädigte
// zeigen ihre Meldung wie beim Öffnen.
void ImageView::Navigate(int dir)
{
    const size_t slash = m_path.find_last_of(L"\\/");
    if (slash == std::wstring::npos) return;
    const std::wstring folder = m_path.substr(0, slash + 1), current = m_path.substr(slash + 1);
    const std::vector<std::wstring> names = FolderNav::ListImages(folder, current);
    std::wstring name = current;
    bool wrapped = false;
    for (size_t tries = 0; tries < names.size(); ++tries) {
        bool stepWrapped = false;
        const int i = FolderNav::Neighbor(names, name, dir, stepWrapped);
        if (i < 0) break;
        wrapped = wrapped || stepWrapped;
        name = names[(size_t)i];
        if (FolderNav::SameName(name, current)) break;   // einmal herum: kein anderes Bild
        const std::wstring path = folder + name;
        ImageFile::Status status = ImageFile::Status::Error;
        std::wstring error;
        auto img = ImageFile::LoadFile(path, status, error);
        Settings::Log(L"nav %+d %ls: status %d%ls %ls", dir, path.c_str(), (int)status,
                      stepWrapped ? L" (wrapped)" : L"", error.c_str());
        if (status == ImageFile::Status::Unsupported) continue;
        const std::wstring oldPath = m_path;
        SetImage(std::move(img), path, error);
        UpdateListerCaption(oldPath, path);
        if (wrapped)
            ShowNavOsd(dir > 0 ? Tr(L"End of folder – back to the first image",
                                    L"Ende des Ordners – weiter mit dem ersten Bild")
                               : Tr(L"Start of folder – on to the last image",
                                    L"Anfang des Ordners – weiter mit dem letzten Bild"));
        return;
    }
    ShowNavOsd(Tr(L"No other images in this folder", L"Keine weiteren Bilder in diesem Ordner"));
}

// Der Lister zeigt den Dateinamen im Titel ("Lister - [C:\…\bild.png]"):
// beim Blättern mitführen. Steht der alte Pfad nicht darin, bleibt er.
void ImageView::UpdateListerCaption(const std::wstring& oldPath, const std::wstring& newPath)
{
    if (m_quickView) return;
    const HWND lister = GetAncestor(m_hwnd, GA_ROOT);
    const int len = GetWindowTextLengthW(lister);
    if (len <= 0) return;
    std::wstring title((size_t)len + 1, L'\0');
    title.resize((size_t)GetWindowTextW(lister, title.data(), len + 1));
    const size_t pos = title.find(oldPath);
    if (pos == std::wstring::npos) return;
    title.replace(pos, oldPath.size(), newPath);
    SetWindowTextW(lister, title.c_str());
}

void ImageView::ForwardKey(UINT vk)
{
    const UINT scan = MapVirtualKeyW(vk, MAPVK_VK_TO_VSC);
    PostMessageW(m_parent, WM_KEYDOWN, vk, 1 | ((LPARAM)scan << 16));
}

void ImageView::OnKeyDown(UINT vk)
{
    const bool ctrl = GetKeyState(VK_CONTROL) < 0;
    const double cx = m_vp.ViewWidth() / 2.0, cy = m_vp.ViewHeight() / 2.0;

    switch (vk) {
    case VK_OEM_PLUS: case VK_ADD:      ZoomStepAt(+1, cx, cy); return;
    case VK_OEM_MINUS: case VK_SUBTRACT: ZoomStepAt(-1, cx, cy); return;
    case '0': case VK_NUMPAD0: case VK_MULTIPLY: FitToWindow(); return;
    case VK_DIVIDE:                     ZoomToAt(1.0, cx, cy); return;
    case VK_SHIFT: case VK_CONTROL: case VK_MENU: case VK_LWIN: case VK_RWIN: return;
    }
    // Weitergeleitet werden nur dieselben Tasten wie bei CsvTC (in TC erprobt).
    if (ctrl) {
        switch (vk) {
        case 'C': case VK_INSERT: CopyToClipboard(); return;
        case 'F': case 'P':       ForwardKey(vk); return;   // Suchen, Drucken (TC)
        }
        return;
    }
    // Pfeiltasten: gezoomtes Bild verschieben; ist das ganze Bild zu sehen,
    // blättern sie im Ordner (nicht in der Schnellansicht: dort blättert TC
    // selbst über den Dateicursor).
    const bool pan = m_vp.CanPan();
    switch (vk) {
    case VK_LEFT:  if (pan) PanKey(-1, 0); else if (!m_quickView) Navigate(-1); return;
    case VK_RIGHT: if (pan) PanKey(+1, 0); else if (!m_quickView) Navigate(+1); return;
    case VK_UP:    if (pan) PanKey(0, -1); else if (!m_quickView) Navigate(-1); return;
    case VK_DOWN:  if (pan) PanKey(0, +1); else if (!m_quickView) Navigate(+1); return;
    case VK_F1:    ShowHelp(); return;
    case VK_ESCAPE:
        // Schnellansicht: Esc gehört TC, nicht dem Plugin.
        if (!m_quickView) ForwardKey(vk);
        return;
    case 'N': case 'P':          // nächste / vorherige Datei
    case VK_F3: case VK_F7:      // weitersuchen / suchen
        ForwardKey(vk);
        return;
    }
    const bool shift = GetKeyState(VK_SHIFT) < 0;
    if (vk >= '1' && vk <= '8' && !shift) ForwardKey(vk);   // Anzeigemodus des Listers
}

void ImageView::UpdateCursor()
{
    POINT pt;
    if (!GetCursorPos(&pt) || WindowFromPoint(pt) != m_hwnd) return;
    SendMessageW(m_hwnd, WM_SETCURSOR, (WPARAM)m_hwnd, MAKELPARAM(HTCLIENT, WM_MOUSEMOVE));
}

void ImageView::ShowOsd(const std::wstring& text)
{
    m_osd = text;
    m_osdZoom = false;
    SetTimer(m_hwnd, kTimerOsd, kOsdMs, nullptr);
    InvalidateRect(m_hwnd, nullptr, FALSE);
}

void ImageView::ShowNavOsd(const std::wstring& text)
{
    m_navOsd = text;
    SetTimer(m_hwnd, kTimerNavOsd, kNavOsdMs, nullptr);
    InvalidateRect(m_hwnd, nullptr, FALSE);
}

std::wstring ImageView::ZoomOsdText() const
{
    std::wstring text = PercentText(m_vp.Scale());
    if (m_vp.IsFit()) text = Fmt(Tr(L"Fit · %1", L"Eingepasst · %1"), { text });
    return text + L"  ·  " + std::to_wstring(m_img->Width()) + L" × " + std::to_wstring(m_img->Height());
}

void ImageView::ShowZoomOsd()
{
    ShowOsd(ZoomOsdText());
    m_osdZoom = true;
}

void ImageView::ShowHelp()
{
    const std::wstring text = Tr(
        L"WebpTC " WEBPTC_VERSION L" – image viewer (WebP, PNG, JPG, GIF, JPEG 2000, GameCube banner)\n\n"
        L"Mouse wheel – zoom around the mouse pointer\n"
        L"+ / − – zoom in / out\n"
        L"0 or * – fit to window\n"
        L"/ (num pad) – actual size (100 %)\n"
        L"Double-click – fit ↔ 100 %\n"
        L"Drag or arrow keys – move the zoomed image\n"
        L"→ ↓ / ← ↑ (whole image visible) – next / previous image in the folder\n"
        L"Ctrl+C – copy the image\n"
        L"Alt+S – convert (PNG, JPG, JPEG 2000, GIF)\n"
        L"N / P – next / previous file\n"
        L"Esc – close Lister",
        L"WebpTC " WEBPTC_VERSION L" – Bildbetrachter (WebP, PNG, JPG, GIF, JPEG 2000, GameCube-Banner)\n\n"
        L"Mausrad – zoomen um den Mauszeiger\n"
        L"+ / − – vergrößern / verkleinern\n"
        L"0 oder * – ins Fenster einpassen\n"
        L"/ (Ziffernblock) – Originalgröße (100 %)\n"
        L"Doppelklick – Einpassen ↔ 100 %\n"
        L"Ziehen oder Pfeiltasten – gezoomtes Bild verschieben\n"
        L"→ ↓ / ← ↑ (ganzes Bild sichtbar) – nächstes / vorheriges Bild im Ordner\n"
        L"Strg+C – Bild kopieren\n"
        L"Alt+S – umwandeln (PNG, JPG, JPEG 2000, GIF)\n"
        L"N / P – nächste / vorherige Datei\n"
        L"Esc – Lister schließen");
    MessageBoxW(m_hwnd, text.c_str(), L"WebpTC", MB_OK | MB_ICONINFORMATION);
}

void ImageView::OpenConverter()
{
    if (!m_img || !m_img->Pixels()) {
        MessageBeep(MB_ICONWARNING);
        return;
    }
    // Der Dialog bekommt Kopien: das Bild hier kann sich währenddessen ändern
    // (Animation, nächste Datei) oder ganz verschwinden.
    ConvertSource src;
    try {
        src.path = m_path;
        src.fileData = m_img->FileData();
        src.pixels.assign(m_img->Pixels(), m_img->Pixels() + m_img->Stride() * (size_t)m_img->Height());
    } catch (const std::bad_alloc&) {
        ShowOsd(Tr(L"Not enough memory to convert", L"Nicht genug Speicher zum Umwandeln"));
        return;
    }
    src.kind = m_img->Kind();
    src.width = m_img->Width();
    src.height = m_img->Height();
    src.hasAlpha = m_img->HasAlpha();
    src.frameIndex = std::max(0, m_img->FrameIndex());
    src.frameCount = m_img->FrameCount();

    const std::weak_ptr<int> alive = m_alive;
    const bool animated = m_img->IsAnimated();
    StopAnimation();   // das gezeigte Bild ist das umgewandelte
    const ConvertResult r = ConvertDialog::Run(GetAncestor(m_hwnd, GA_ROOT), std::move(src), m_showFlags);
    if (alive.expired()) return;   // Betrachter wurde währenddessen geschlossen
    if (animated && m_img && m_img->IsAnimated()) StartAnimation();
    SetFocus(m_hwnd);
    if (r.saved)
        ShowOsd(Fmt(Tr(L"Saved: %1 (%2)", L"Gespeichert: %1 (%2)"),
                    { FileName(r.path), Converter::FormatBytes(r.bytes) }));
}

bool ImageView::CopyToClipboard()
{
    if (!m_img || !m_img->Pixels()) return false;
    const int w = m_img->Width(), h = m_img->Height();
    const size_t stride = m_img->Stride();
    const uint64_t bytes = (uint64_t)stride * (uint64_t)h;
    HGLOBAL mem = bytes < 0x7FFFFFFF - sizeof(BITMAPV5HEADER)
                      ? GlobalAlloc(GMEM_MOVEABLE, sizeof(BITMAPV5HEADER) + (size_t)bytes) : nullptr;
    auto* hdr = mem ? static_cast<BITMAPV5HEADER*>(GlobalLock(mem)) : nullptr;
    if (!hdr) {
        if (mem) GlobalFree(mem);
        ShowOsd(Tr(L"Not enough memory to copy", L"Nicht genug Speicher zum Kopieren"));
        return false;
    }
    memset(hdr, 0, sizeof(*hdr));
    hdr->bV5Size = sizeof(BITMAPV5HEADER);
    hdr->bV5Width = w;
    hdr->bV5Height = h;   // von unten nach oben: lesen die meisten Programme richtig
    hdr->bV5Planes = 1;
    hdr->bV5BitCount = 32;
    hdr->bV5Compression = BI_BITFIELDS;
    hdr->bV5SizeImage = (DWORD)bytes;
    hdr->bV5RedMask = 0x00FF0000;
    hdr->bV5GreenMask = 0x0000FF00;
    hdr->bV5BlueMask = 0x000000FF;
    hdr->bV5AlphaMask = 0xFF000000;
    hdr->bV5CSType = LCS_sRGB;
    hdr->bV5Intent = LCS_GM_IMAGES;
    // Zwischenablage erwartet nicht vormultipliziertes Alpha.
    auto* dst = reinterpret_cast<uint8_t*>(hdr + 1);
    for (int y = 0; y < h; ++y) {
        const uint8_t* s = m_img->Pixels() + (size_t)(h - 1 - y) * stride;
        uint8_t* d = dst + (size_t)y * stride;
        for (int x = 0; x < w; ++x, s += 4, d += 4) {
            const unsigned a = s[3];
            if (a == 255) {
                memcpy(d, s, 4);
            } else if (a == 0) {
                memset(d, 0, 4);
            } else {
                for (int c = 0; c < 3; ++c) d[c] = (uint8_t)std::min(255u, (s[c] * 255u + a / 2) / a);
                d[3] = (uint8_t)a;
            }
        }
    }
    GlobalUnlock(mem);

    bool ok = false;
    if (OpenClipboard(m_hwnd)) {
        EmptyClipboard();
        ok = SetClipboardData(CF_DIBV5, mem) != nullptr;
        CloseClipboard();
    }
    if (!ok) GlobalFree(mem);
    ShowOsd(ok ? Tr(L"Image copied", L"Bild kopiert") : Tr(L"Clipboard not available", L"Zwischenablage nicht verfügbar"));
    return ok;
}

// ── Animation ────────────────────────────────────────────────────────────────

// SetTimer rundet auf ~15,6 ms auf. Deshalb gegen eine absolute Zielzeit
// planen, sonst liefen schnelle Animationen spürbar zu langsam.
void ImageView::StartAnimation()
{
    if (!m_img || !m_img->IsAnimated()) return;
    m_nextFrameAt = GetTickCount64() + (ULONGLONG)m_img->FrameDurationMs();
    SetTimer(m_hwnd, kTimerAnim, (UINT)m_img->FrameDurationMs(), nullptr);
}

void ImageView::StopAnimation()
{
    KillTimer(m_hwnd, kTimerAnim);
}

void ImageView::OnAnimationTimer()
{
    KillTimer(m_hwnd, kTimerAnim);
    if (!m_img || !m_img->Advance()) return;
    m_bitmapDirty = true;
    InvalidateRect(m_hwnd, nullptr, FALSE);
    const ULONGLONG now = GetTickCount64();
    m_nextFrameAt += (ULONGLONG)m_img->FrameDurationMs();
    // Weit zurück (z. B. nach Ruhezustand oder blockiertem TC): neu anfangen.
    if (m_nextFrameAt + 1000 < now) m_nextFrameAt = now + (ULONGLONG)m_img->FrameDurationMs();
    const UINT delay = m_nextFrameAt > now ? (UINT)(m_nextFrameAt - now) : USER_TIMER_MINIMUM;
    SetTimer(m_hwnd, kTimerAnim, std::max<UINT>(delay, USER_TIMER_MINIMUM), nullptr);
}

// ── Fensternachrichten ───────────────────────────────────────────────────────

LRESULT CALLBACK ImageView::WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)cs->lpCreateParams);
        reinterpret_cast<ImageView*>(cs->lpCreateParams)->m_hwnd = hwnd;
    }
    auto* self = reinterpret_cast<ImageView*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (!self) return DefWindowProcW(hwnd, msg, wp, lp);
    // Keine Ausnahme darf in user32 bzw. Total Commander landen.
    try {
        return self->HandleMessage(msg, wp, lp);
    } catch (...) {
        Settings::Log(L"exception in message 0x%04X", msg);
        return DefWindowProcW(hwnd, msg, wp, lp);
    }
}

LRESULT ImageView::HandleMessage(UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_PAINT: {
        PAINTSTRUCT ps;
        BeginPaint(m_hwnd, &ps);
        Render();
        EndPaint(m_hwnd, &ps);
        return 0;
    }
    case WM_ERASEBKGND:
        return 1;

    case WM_SIZE: {
        const int w = LOWORD(lp), h = HIWORD(lp);
        if (m_rt) m_rt->Resize(D2D1::SizeU((UINT32)std::max(w, 1), (UINT32)std::max(h, 1)));
        m_vp.SetView(w, h);
        // Sichtbare Zoom-Anzeige mitführen (eingepasst ändert sich der Maßstab).
        if (m_osdZoom && !m_osd.empty() && m_img) m_osd = ZoomOsdText();
        InvalidateRect(m_hwnd, nullptr, FALSE);
        return 0;
    }
    case WM_DPICHANGED_AFTERPARENT:
        m_dpi = GetDpiForWindow(m_hwnd);
        if (!m_dpi) m_dpi = 96;
        m_checker.Reset();
        m_msgFormat.Reset();
        m_osdFormat.Reset();
        InvalidateRect(m_hwnd, nullptr, FALSE);
        return 0;

    case WM_GETDLGCODE:
        return DLGC_WANTALLKEYS | DLGC_WANTARROWS | DLGC_WANTCHARS;
    case WM_SETFOCUS:
        if (m_quickView) PostMessageW(m_parent, WM_COMMAND, MAKEWPARAM(0, itm_focus), (LPARAM)m_hwnd);
        return 0;
    case WM_KEYDOWN:
        OnKeyDown((UINT)wp);
        return 0;
    case WM_CHAR:
        return 0;
    case WM_SYSKEYDOWN:
        // Alt+S: umwandeln. Alles andere mit Alt (Lister-Menü, Alt+F4)
        // übernimmt DefWindowProc.
        if (wp == 'S' && GetKeyState(VK_CONTROL) >= 0 && GetKeyState(VK_SHIFT) >= 0) {
            OpenConverter();
            return 0;   // this kann hier schon zerstört sein
        }
        break;
    case WM_SYSCHAR:
        // Gehört zu Alt+S: sonst sucht DefWindowProc einen Menüpunkt mit S.
        if (wp == L's' || wp == L'S') return 0;
        break;

    case WM_MOUSEWHEEL: {
        POINT pt = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };   // Bildschirmkoordinaten
        ScreenToClient(m_hwnd, &pt);
        m_wheelAccum += GET_WHEEL_DELTA_WPARAM(wp);
        const int steps = m_wheelAccum / WHEEL_DELTA;
        m_wheelAccum %= WHEEL_DELTA;
        if (steps) ZoomStepAt(steps, pt.x, pt.y);
        return 0;
    }
    case WM_LBUTTONDOWN:
        SetFocus(m_hwnd);
        if (m_img && m_vp.CanPan()) {
            m_dragging = true;
            m_dragLast = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
            SetCapture(m_hwnd);
            SetCursor(LoadCursorW(nullptr, IDC_SIZEALL));
        }
        return 0;
    case WM_MOUSEMOVE:
        if (m_dragging) {
            const POINT pt = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
            m_vp.PanBy(pt.x - m_dragLast.x, pt.y - m_dragLast.y);
            m_dragLast = pt;
            InvalidateRect(m_hwnd, nullptr, FALSE);
        }
        return 0;
    case WM_LBUTTONUP:
        if (m_dragging) ReleaseCapture();
        return 0;
    case WM_CAPTURECHANGED:
        m_dragging = false;
        UpdateCursor();
        return 0;
    case WM_LBUTTONDBLCLK: {
        SetFocus(m_hwnd);
        if (!m_img) return 0;
        if (m_vp.IsFit() && m_vp.Scale() < 1.0) ZoomToAt(1.0, GET_X_LPARAM(lp), GET_Y_LPARAM(lp));
        else FitToWindow();
        return 0;
    }
    case WM_RBUTTONDOWN: case WM_MBUTTONDOWN:
        SetFocus(m_hwnd);
        return 0;
    case WM_SETCURSOR:
        if (LOWORD(lp) == HTCLIENT) {
            const wchar_t* id = m_dragging ? IDC_SIZEALL : (m_img && m_vp.CanPan()) ? IDC_HAND : IDC_ARROW;
            SetCursor(LoadCursorW(nullptr, id));
            return TRUE;
        }
        break;

    case WM_TIMER:
        if (wp == kTimerAnim) {
            OnAnimationTimer();
        } else if (wp == kTimerOsd) {
            KillTimer(m_hwnd, kTimerOsd);
            m_osd.clear();
            InvalidateRect(m_hwnd, nullptr, FALSE);
        } else if (wp == kTimerNavOsd) {
            KillTimer(m_hwnd, kTimerNavOsd);
            m_navOsd.clear();
            InvalidateRect(m_hwnd, nullptr, FALSE);
        }
        return 0;

    case WM_DESTROY:
        KillTimer(m_hwnd, kTimerAnim);
        KillTimer(m_hwnd, kTimerOsd);
        KillTimer(m_hwnd, kTimerNavOsd);
        DiscardDeviceResources();
        return 0;
    }
    return DefWindowProcW(m_hwnd, msg, wp, lp);
}
