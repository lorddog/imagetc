/**
 * WebpTC — Total Commander WLX plugin for viewing WebP images.
 *
 * Copyright (c) 2026 LordDog
 * Open source — feel free to use, modify, and distribute.
 * Credits are appreciated but not required.
 */
#include "GcnBanner.h"
#include "Lang.h"
#include <cstring>

using Lang::Tr;

namespace GcnBanner {

namespace {

constexpr size_t kImageOffset = 0x20;
constexpr size_t kImageBytes = (size_t)kWidth * kHeight * 2;
constexpr int    kTile = 4;

// Ein RGB5A3-Wert (16 Bit) als B, G, R, A mit je 8 Bit, gerades Alpha.
void ToBgra(unsigned v, uint8_t* d)
{
    if (v & 0x8000) {   // deckend: 1RRRRRGGGGGBBBBB
        const unsigned r = (v >> 10) & 0x1F, g = (v >> 5) & 0x1F, b = v & 0x1F;
        d[0] = (uint8_t)((b << 3) | (b >> 2));
        d[1] = (uint8_t)((g << 3) | (g >> 2));
        d[2] = (uint8_t)((r << 3) | (r >> 2));
        d[3] = 255;
    } else {            // mit Transparenz: 0AAARRRRGGGGBBBB
        const unsigned a = (v >> 12) & 0x7, r = (v >> 8) & 0xF, g = (v >> 4) & 0xF, b = v & 0xF;
        d[0] = (uint8_t)(b * 17);
        d[1] = (uint8_t)(g * 17);
        d[2] = (uint8_t)(r * 17);
        d[3] = (uint8_t)((a << 5) | (a << 2) | (a >> 1));
    }
}

} // namespace

bool IsBanner(const uint8_t* data, size_t size)
{
    return data && size >= 4 && (memcmp(data, "BNR1", 4) == 0 || memcmp(data, "BNR2", 4) == 0);
}

bool Decode(const uint8_t* data, size_t size, bool premultiplied, std::vector<uint8_t>& pixels, int& w, int& h,
            std::wstring& error)
{
    if (!IsBanner(data, size)) {
        error = Tr(L"Not a GameCube banner", L"Kein GameCube-Banner");
        return false;
    }
    if (size < kImageOffset + kImageBytes) {
        error = Tr(L"The file is incomplete", L"Die Datei ist unvollständig");
        return false;
    }
    pixels.assign((size_t)kWidth * kHeight * 4, 0);
    // Die Pixel liegen in Kacheln zu 4 × 4 vor, nicht zeilenweise; je Pixel
    // zwei Byte, höherwertiges zuerst.
    const uint8_t* p = data + kImageOffset;
    for (int ty = 0; ty < kHeight; ty += kTile)
        for (int tx = 0; tx < kWidth; tx += kTile)
            for (int y = ty; y < ty + kTile; ++y)
                for (int x = tx; x < tx + kTile; ++x, p += 2) {
                    uint8_t* d = &pixels[((size_t)y * kWidth + (size_t)x) * 4];
                    ToBgra((unsigned)p[0] << 8 | p[1], d);
                    if (premultiplied && d[3] != 255)
                        for (int c = 0; c < 3; ++c) d[c] = (uint8_t)((d[c] * d[3] + 127) / 255);
                }
    w = kWidth;
    h = kHeight;
    return true;
}

} // namespace GcnBanner
