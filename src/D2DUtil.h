/**
 * WebpTC — Total Commander WLX plugin for viewing WebP images.
 *
 * Copyright (c) 2026 LordDog
 * Open source — feel free to use, modify, and distribute.
 * Credits are appreciated but not required.
 *
 * Gemeinsame Direct2D-Hilfen für Betrachter und Umwandeln-Vorschau.
 */
#pragma once
#include <windows.h>
#include <d2d1_1.h>
#include <wrl/client.h>
#include "Lang.h"
#include "PixelOps.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cwchar>
#include <string>
#include <vector>

namespace D2DUtil {

inline D2D1_COLOR_F ToColor(COLORREF c, float alpha = 1.0f)
{
    return D2D1::ColorF(GetRValue(c) / 255.0f, GetGValue(c) / 255.0f, GetBValue(c) / 255.0f, alpha);
}

// BGRA mit vormultipliziertem Alpha, 96 dpi (1 DIP = 1 Pixel)
inline D2D1_BITMAP_PROPERTIES PremulBgra()
{
    return D2D1::BitmapProperties(D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96.0f,
                                  96.0f);
}

// Schachbrett-Pinsel unter durchsichtigen Bildteilen, Zellen cell Pixel groß
inline bool MakeChecker(ID2D1RenderTarget* rt, COLORREF ca, COLORREF cb, int cell,
                        Microsoft::WRL::ComPtr<ID2D1BitmapBrush>& out)
{
    const int size = cell * 2;
    std::vector<uint32_t> px((size_t)size * size);
    const auto bgra = [](COLORREF c) {
        return 0xFF000000u | ((uint32_t)GetRValue(c) << 16) | ((uint32_t)GetGValue(c) << 8) | GetBValue(c);
    };
    const uint32_t a = bgra(ca), b = bgra(cb);
    for (int y = 0; y < size; ++y)
        for (int x = 0; x < size; ++x) px[(size_t)y * size + x] = ((x < cell) == (y < cell)) ? a : b;
    Microsoft::WRL::ComPtr<ID2D1Bitmap> bmp;
    if (FAILED(rt->CreateBitmap(D2D1::SizeU(size, size), px.data(), size * 4, PremulBgra(), bmp.GetAddressOf())))
        return false;
    const D2D1_BITMAP_BRUSH_PROPERTIES bbp = D2D1::BitmapBrushProperties(
        D2D1_EXTEND_MODE_WRAP, D2D1_EXTEND_MODE_WRAP, D2D1_BITMAP_INTERPOLATION_MODE_NEAREST_NEIGHBOR);
    return SUCCEEDED(rt->CreateBitmapBrush(bmp.Get(), bbp, out.ReleaseAndGetAddressOf()));
}

// Bitmap aus vormultipliziertem BGRA (Zeilenabstand w * 4). Ist das Bild
// größer, als die Grafikkarte erlaubt (meist 16384 Pixel je Seite), wird es
// um den ganzzahligen Faktor factor verkleinert (Mittelwert je Block) und
// trotzdem in voller Bildgröße gezeichnet: dann etwas weicher, aber ganz.
inline HRESULT CreateFittedBitmap(ID2D1RenderTarget* rt, const uint8_t* px, int w, int h, int& factor,
                                  ID2D1Bitmap** out)
{
    const UINT32 maxSize = std::min<UINT32>(rt->GetMaximumBitmapSize(), 0x7FFFFFFF);
    factor = Pixels::FitFactor(w, h, (int)maxSize);
    if (factor == 1) return rt->CreateBitmap(D2D1::SizeU((UINT32)w, (UINT32)h), px, (UINT32)w * 4, PremulBgra(), out);
    std::vector<uint8_t> reduced;
    int rw = 0, rh = 0;
    if (!Pixels::DownscaleBox(px, w, h, (size_t)w * 4, factor, reduced, rw, rh)) return E_OUTOFMEMORY;
    return rt->CreateBitmap(D2D1::SizeU((UINT32)rw, (UINT32)rh), reduced.data(), (UINT32)rw * 4, PremulBgra(), out);
}

// Bild im Maßstab s zeichnen. Verkleinern: hochwertig kubisch (vermeidet
// Flimmern beim Einpassen), leicht vergrößern: kubisch, ab 400 % und bei
// genau 100 %: Pixel exakt. dc fehlt nur vor Windows 8 (dann linear).
// factor: um so viel ist die Bitmap kleiner als das Bild (siehe
// CreateFittedBitmap); maßgeblich ist der Maßstab der Bitmap.
inline void DrawScaled(ID2D1RenderTarget* rt, ID2D1DeviceContext* dc, ID2D1Bitmap* bmp, const D2D1_RECT_F& dest,
                       double s, int factor = 1)
{
    s *= factor;
    const bool exact = std::fabs(s - 1.0) < 1e-9 || s >= 4.0 - 1e-9;
    if (dc) {
        const D2D1_INTERPOLATION_MODE mode = exact ? D2D1_INTERPOLATION_MODE_NEAREST_NEIGHBOR
                                             : s < 1.0 ? D2D1_INTERPOLATION_MODE_HIGH_QUALITY_CUBIC
                                                       : D2D1_INTERPOLATION_MODE_CUBIC;
        dc->DrawBitmap(bmp, dest, 1.0f, mode, nullptr, nullptr);
    } else {
        rt->DrawBitmap(bmp, dest, 1.0f,
                       exact ? D2D1_BITMAP_INTERPOLATION_MODE_NEAREST_NEIGHBOR : D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
    }
}

// "45 %", unter 10 % mit einer Nachkommastelle ("3,3 %")
inline std::wstring PercentText(double scale)
{
    const double pct = scale * 100.0;
    wchar_t buf[32];
    if (pct >= 9.95) swprintf_s(buf, L"%.0f", pct);
    else swprintf_s(buf, L"%.1f", pct);
    std::wstring s = buf;
    if (Lang::IsGerman()) std::replace(s.begin(), s.end(), L'.', L',');
    return s + L" %";
}

} // namespace D2DUtil
