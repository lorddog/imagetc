/**
 * WebpTC — Total Commander WLX plugin for viewing WebP images.
 *
 * Copyright (c) 2026 LordDog
 * Open source — feel free to use, modify, and distribute.
 * Credits are appreciated but not required.
 */
#include "PixelOps.h"
#include <algorithm>
#include <cstring>
#include <new>

namespace Pixels {

namespace {

// Ausrichtung aus einem TIFF-Block (Inhalt des EXIF-Segments ab "II"/"MM")
int TiffOrientation(const uint8_t* t, size_t n)
{
    if (n < 8) return 1;
    bool le;
    if (t[0] == 'I' && t[1] == 'I') le = true;
    else if (t[0] == 'M' && t[1] == 'M') le = false;
    else return 1;
    const auto u16 = [&](size_t o) -> unsigned {
        return le ? (unsigned)(t[o] | (t[o + 1] << 8)) : (unsigned)((t[o] << 8) | t[o + 1]);
    };
    const auto u32 = [&](size_t o) -> uint32_t {
        return le ? (uint32_t)t[o] | ((uint32_t)t[o + 1] << 8) | ((uint32_t)t[o + 2] << 16) | ((uint32_t)t[o + 3] << 24)
                  : ((uint32_t)t[o] << 24) | ((uint32_t)t[o + 1] << 16) | ((uint32_t)t[o + 2] << 8) | (uint32_t)t[o + 3];
    };
    if (u16(2) != 42) return 1;
    const uint32_t ifd = u32(4);
    if (ifd < 8 || (uint64_t)ifd + 2 > n) return 1;
    const unsigned count = u16(ifd);
    for (unsigned i = 0; i < count; ++i) {
        const uint64_t e = (uint64_t)ifd + 2 + (uint64_t)i * 12;
        if (e + 12 > n) break;
        if (u16((size_t)e) != 0x0112) continue;
        // Typ SHORT, ein Wert: steht in den ersten zwei Bytes des Wertfelds
        if (u16((size_t)e + 2) != 3 || u32((size_t)e + 4) != 1) return 1;
        const unsigned v = u16((size_t)e + 8);
        return v >= 1 && v <= 8 ? (int)v : 1;
    }
    return 1;
}

} // namespace

int JpegExifOrientation(const uint8_t* d, size_t n)
{
    if (!d || n < 4 || d[0] != 0xFF || d[1] != 0xD8) return 1;
    size_t p = 2;
    while (p + 4 <= n) {
        if (d[p] != 0xFF) return 1;
        const uint8_t m = d[p + 1];
        if (m == 0xFF) {   // Füllbyte
            ++p;
            continue;
        }
        if (m == 0xDA || m == 0xD9) return 1;   // Bilddaten beginnen: keine EXIF-Daten davor
        if (m == 0x01 || (m >= 0xD0 && m <= 0xD7)) {
            p += 2;
            continue;
        }
        const size_t len = (size_t)((d[p + 2] << 8) | d[p + 3]);
        if (len < 2 || p + 2 + len > n) return 1;
        if (m == 0xE1 && len >= 8 && memcmp(d + p + 4, "Exif\0\0", 6) == 0)
            return TiffOrientation(d + p + 10, len - 8);
        p += 2 + len;
    }
    return 1;
}

bool ApplyOrientation(std::vector<uint8_t>& px, int& w, int& h, int o)
{
    if (o < 2 || o > 8 || w <= 0 || h <= 0) return true;
    const bool swap = o >= 5;
    const int ow = swap ? h : w, oh = swap ? w : h;
    std::vector<uint8_t> out;
    try {
        out.resize((size_t)ow * oh * 4);
    } catch (const std::bad_alloc&) {
        return false;
    }
    const uint32_t* s = reinterpret_cast<const uint32_t*>(px.data());
    uint32_t* d = reinterpret_cast<uint32_t*>(out.data());
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            int dx, dy;
            switch (o) {
            case 2:  dx = w - 1 - x; dy = y;         break;   // waagerecht gespiegelt
            case 3:  dx = w - 1 - x; dy = h - 1 - y; break;   // 180°
            case 4:  dx = x;         dy = h - 1 - y; break;   // senkrecht gespiegelt
            case 5:  dx = y;         dy = x;         break;   // an der Hauptdiagonale gespiegelt
            case 6:  dx = h - 1 - y; dy = x;         break;   // 90° im Uhrzeigersinn
            case 7:  dx = h - 1 - y; dy = w - 1 - x; break;   // an der Nebendiagonale gespiegelt
            default: dx = y;         dy = w - 1 - x; break;   // 8: 90° gegen den Uhrzeigersinn
            }
            d[(size_t)dy * ow + dx] = s[(size_t)y * w + x];
        }
    }
    px.swap(out);
    w = ow;
    h = oh;
    return true;
}

int FitFactor(int w, int h, int maxSize)
{
    if (maxSize <= 0 || w <= 0 || h <= 0) return 1;
    const int fw = (w + maxSize - 1) / maxSize, fh = (h + maxSize - 1) / maxSize;
    return std::max(1, std::max(fw, fh));
}

bool DownscaleBox(const uint8_t* src, int w, int h, size_t stride, int f, std::vector<uint8_t>& out, int& ow, int& oh)
{
    out.clear();
    ow = oh = 0;
    if (!src || w <= 0 || h <= 0 || f < 1) return false;
    const int tw = (w + f - 1) / f, th = (h + f - 1) / f;
    std::vector<uint32_t> sum;
    try {
        out.resize((size_t)tw * th * 4);
        sum.resize((size_t)tw * 4);
    } catch (const std::bad_alloc&) {
        out.clear();
        return false;
    }
    for (int ty = 0; ty < th; ++ty) {
        std::fill(sum.begin(), sum.end(), 0u);
        const int y0 = ty * f, y1 = std::min(h, y0 + f);
        for (int y = y0; y < y1; ++y) {
            const uint8_t* row = src + (size_t)y * stride;
            for (int x = 0; x < w; ++x) {
                uint32_t* s = &sum[(size_t)(x / f) * 4];
                const uint8_t* p = row + (size_t)x * 4;
                s[0] += p[0];
                s[1] += p[1];
                s[2] += p[2];
                s[3] += p[3];
            }
        }
        uint8_t* d = &out[(size_t)ty * tw * 4];
        for (int tx = 0; tx < tw; ++tx) {
            const uint32_t n = (uint32_t)((std::min(w, (tx + 1) * f) - tx * f) * (y1 - y0));
            for (int c = 0; c < 4; ++c) d[(size_t)tx * 4 + c] = (uint8_t)((sum[(size_t)tx * 4 + c] + n / 2) / n);
        }
    }
    ow = tw;
    oh = th;
    return true;
}

// ── GifCanvas ────────────────────────────────────────────────────────────────

bool GifCanvas::Init(int w, int h)
{
    m_w = m_h = 0;
    m_saved.clear();
    m_prevDisposal = 0;
    if (w <= 0 || h <= 0) return false;
    try {
        m_canvas.assign((size_t)w * h * 4, 0);
    } catch (const std::bad_alloc&) {
        m_canvas.clear();
        return false;
    }
    m_w = w;
    m_h = h;
    return true;
}

void GifCanvas::Reset()
{
    std::fill(m_canvas.begin(), m_canvas.end(), (uint8_t)0);
    m_saved.clear();
    m_prevDisposal = 0;
}

void GifCanvas::Clear(int x0, int y0, int x1, int y1)
{
    for (int y = y0; y < y1; ++y)
        memset(&m_canvas[((size_t)y * m_w + x0) * 4], 0, (size_t)(x1 - x0) * 4);
}

bool GifCanvas::Draw(const Frame& f)
{
    if (m_canvas.empty()) return false;
    // Entsorgung des vorigen Bildes
    if (m_prevDisposal == 2) {
        Clear(m_px0, m_py0, m_px1, m_py1);
    } else if (m_prevDisposal == 3 && m_saved.size() == m_canvas.size()) {
        std::copy(m_saved.begin(), m_saved.end(), m_canvas.begin());
    }
    const int x0 = std::max(0, f.left), y0 = std::max(0, f.top);
    const int x1 = std::min(m_w, f.left + f.width), y1 = std::min(m_h, f.top + f.height);
    if (f.disposal == 3) {
        try {
            m_saved = m_canvas;
        } catch (const std::bad_alloc&) {
            return false;
        }
    }
    if (f.bgra) {
        for (int y = y0; y < y1; ++y) {
            const uint8_t* s = f.bgra + (size_t)(y - f.top) * f.stride + (size_t)(x0 - f.left) * 4;
            uint8_t* d = &m_canvas[((size_t)y * m_w + x0) * 4];
            for (int x = x0; x < x1; ++x, s += 4, d += 4)
                if (s[3]) memcpy(d, s, 4);
        }
    }
    m_prevDisposal = f.disposal;
    m_px0 = x0;
    m_py0 = y0;
    m_px1 = std::max(x0, x1);
    m_py1 = std::max(y0, y1);
    return true;
}

} // namespace Pixels
