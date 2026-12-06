/**
 * WebpTC — Total Commander WLX plugin for viewing WebP images.
 *
 * Copyright (c) 2026 LordDog
 * Open source — feel free to use, modify, and distribute.
 * Credits are appreciated but not required.
 *
 * Anzeigefenster: zeichnet das Bild mit Direct2D (Hardware, Alpha, gute
 * Verkleinerung), zoomt mit Mausrad und + / −, verschiebt per Ziehen und
 * blättert mit den Pfeiltasten durch die Bilder im Ordner.
 */
#pragma once
#include "Theme.h"
#include "Viewport.h"
#include "ImageFile.h"
#include <windows.h>
#include <d2d1_1.h>
#include <dwrite.h>
#include <wrl/client.h>
#include <memory>
#include <string>

class ImageView {
public:
    static bool RegisterWindowClass(HINSTANCE hInst);
    static void UnregisterWindowClass(HINSTANCE hInst);
    // nullptr, wenn die Datei keine WebP-Datei ist (TC nimmt dann einen
    // anderen Viewer). Beschädigte WebP-Dateien zeigen eine Meldung.
    static std::unique_ptr<ImageView> Create(HWND parent, const std::wstring& path, int showFlags);
    ~ImageView();

    ImageView(const ImageView&) = delete;
    ImageView& operator=(const ImageView&) = delete;

    HWND Hwnd() const { return m_hwnd; }

    // ── Aufrufe von Total Commander ────────────────────────────────────────
    bool LoadNext(const std::wstring& path, int showFlags);
    void NewParams(int showFlags);
    bool CopyToClipboard();

private:
    template <class T> using ComPtr = Microsoft::WRL::ComPtr<T>;

    ImageView(HWND parent, int showFlags);
    static LRESULT CALLBACK WndProc(HWND, UINT, WPARAM, LPARAM);
    LRESULT HandleMessage(UINT msg, WPARAM wp, LPARAM lp);

    void SetImage(std::unique_ptr<ImageFile> img, const std::wstring& path, const std::wstring& error);
    void ApplyTheme();

    // Direct2D
    bool CreateDeviceResources();
    void DiscardDeviceResources();
    bool EnsureBitmap();
    void EnsureChecker();
    void EnsureTextFormats();
    void Render();
    void DrawImage();
    void DrawMessage(const std::wstring& text);
    void DrawOsd(const std::wstring& text, bool topLeft);

    // Bedienung
    void ZoomStepAt(int steps, double x, double y);
    void ZoomToAt(double scale, double x, double y);
    void FitToWindow();
    void PanKey(int dx, int dy);
    void Navigate(int dir);
    void UpdateListerCaption(const std::wstring& oldPath, const std::wstring& newPath);
    void OnKeyDown(UINT vk);
    void ForwardKey(UINT vk);
    void UpdateCursor();
    void ShowOsd(const std::wstring& text);
    void ShowNavOsd(const std::wstring& text);
    void ShowZoomOsd();
    std::wstring ZoomOsdText() const;
    void ShowHelp();
    void OpenConverter();
    int  Px(int dip96) const { return MulDiv(dip96, (int)m_dpi, 96); }

    // Animation
    void StartAnimation();
    void StopAnimation();
    void OnAnimationTimer();

    HWND     m_parent = nullptr;
    HWND     m_hwnd = nullptr;
    bool     m_quickView = false;
    int      m_showFlags = 0;
    UINT     m_dpi = 96;
    Palette  m_pal{};

    std::wstring               m_path;
    std::unique_ptr<ImageFile> m_img;
    std::wstring               m_error;        // Laden fehlgeschlagen
    std::wstring               m_renderError;  // Bild passt nicht auf die Grafikkarte
    Viewport                   m_vp;
    int                        m_bitmapFactor = 1;   // Bitmap um diesen Faktor kleiner als das Bild

    ComPtr<ID2D1Factory>          m_factory;
    ComPtr<IDWriteFactory>        m_dwrite;
    ComPtr<ID2D1HwndRenderTarget> m_rt;
    ComPtr<ID2D1DeviceContext>    m_dc;        // ab Windows 8: bessere Skalierung
    ComPtr<ID2D1Bitmap>           m_bitmap;
    ComPtr<ID2D1BitmapBrush>      m_checker;
    ComPtr<ID2D1SolidColorBrush>  m_brush;
    ComPtr<IDWriteTextFormat>     m_msgFormat, m_osdFormat;
    bool                          m_bitmapDirty = false;
    ULONGLONG                     m_nextFrameAt = 0;   // Animation: Zeitpunkt des nächsten Frames

    bool  m_dragging = false;
    POINT m_dragLast{};
    int   m_wheelAccum = 0;

    std::wstring m_osd;               // Hinweis unten rechts (Zoom, Kopieren …)
    bool         m_osdZoom = false;   // m_osd zeigt den Zoom (bei Größenänderung aktualisieren)
    std::wstring m_navOsd;            // Hinweis oben links beim Blättern im Ordner

    // Läuft ab, sobald das Objekt zerstört ist: der Umwandeln-Dialog ist modal
    // und kehrt womöglich erst zurück, nachdem TC den Betrachter geschlossen hat.
    std::shared_ptr<int> m_alive = std::make_shared<int>(0);
};
