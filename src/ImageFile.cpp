/**
 * WebpTC — Total Commander WLX plugin for viewing WebP images.
 *
 * Copyright (c) 2026 LordDog
 * Open source — feel free to use, modify, and distribute.
 * Credits are appreciated but not required.
 */
#include "ImageFile.h"
#include "Converter.h"
#include "GcnBanner.h"
#include "Jpeg2000.h"
#include "Lang.h"
#include "PixelOps.h"
#include <windows.h>
#include <objidl.h>
#include <wincodec.h>
#include <wrl/client.h>
#include <webp/decode.h>
#include <webp/demux.h>
#include <algorithm>
#include <climits>
#include <cstring>
#include <new>

using Lang::Fmt;
using Lang::Tr;
using Microsoft::WRL::ComPtr;

// Frame-Quelle einer Animation. Next liefert nach Reset den ersten Frame;
// die Pixel gelten bis zum nächsten Aufruf. rawMs: Dauer laut Datei.
struct ImageFile::Anim {
    virtual ~Anim() = default;
    virtual bool Next(const uint8_t*& frame, int& rawMs, std::wstring& error) = 0;
    virtual void Reset() = 0;
};

namespace {

// Mehr als 1 GiB lesen wir nicht ein, das wäre ohnehin nicht darstellbar.
constexpr uint64_t kMaxFileSize = 1ull << 30;

const wchar_t* NoMemory() { return Tr(L"Not enough memory for this image", L"Nicht genug Speicher für dieses Bild"); }
const wchar_t* TooLarge() { return Tr(L"The image is too large", L"Das Bild ist zu groß"); }
const wchar_t* Damaged() { return Tr(L"The file is damaged or incomplete", L"Die Datei ist beschädigt oder unvollständig"); }
const wchar_t* NoSuchFrame() { return Tr(L"The frame does not exist", L"Den Frame gibt es nicht"); }

std::wstring StatusText(VP8StatusCode st)
{
    switch (st) {
    case VP8_STATUS_OUT_OF_MEMORY:       return Tr(L"Not enough memory", L"Nicht genug Speicher");
    case VP8_STATUS_UNSUPPORTED_FEATURE: return Tr(L"Unsupported WebP feature", L"Nicht unterstützte WebP-Funktion");
    case VP8_STATUS_NOT_ENOUGH_DATA:     return Tr(L"The file is incomplete", L"Die Datei ist unvollständig");
    default:                             return Tr(L"The file is damaged", L"Die Datei ist beschädigt");
    }
}

bool ReadWholeFile(const std::wstring& path, std::vector<uint8_t>& out, std::wstring& error)
{
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           nullptr, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        error = Tr(L"The file cannot be opened", L"Die Datei lässt sich nicht öffnen");
        return false;
    }
    bool ok = false;
    LARGE_INTEGER size{};
    if (!GetFileSizeEx(h, &size)) {
        error = Tr(L"The file cannot be read", L"Die Datei lässt sich nicht lesen");
    } else if ((uint64_t)size.QuadPart > kMaxFileSize) {
        error = Tr(L"The file is too large", L"Die Datei ist zu groß");
    } else {
        try {
            out.resize((size_t)size.QuadPart);
            size_t done = 0;
            ok = true;
            while (done < out.size()) {
                DWORD chunk = (DWORD)std::min<size_t>(out.size() - done, 64u << 20), got = 0;
                if (!ReadFile(h, out.data() + done, chunk, &got, nullptr) || got == 0) {
                    error = Tr(L"The file cannot be read", L"Die Datei lässt sich nicht lesen");
                    ok = false;
                    break;
                }
                done += got;
            }
        } catch (const std::bad_alloc&) {
            error = Tr(L"Not enough memory", L"Nicht genug Speicher");
            ok = false;
        }
    }
    CloseHandle(h);
    return ok;
}

// Fehlt das Dateiende? PNG: IEND-Block, JPG: EOI-Marke (irgendwo: hinter
// manchen Fotos hängt noch ein Video), GIF: Endbyte 0x3B (kurz vor Schluss).
// Im Zweifel "vollständig".
bool LooksTruncated(ImageKind kind, const std::vector<uint8_t>& d)
{
    const auto contains = [&](const uint8_t* from, const char* pat, size_t n) {
        const uint8_t* end = d.data() + d.size();
        for (const uint8_t* p = from; p && p + n <= end;) {
            p = static_cast<const uint8_t*>(memchr(p, (uint8_t)pat[0], (size_t)(end - p)));
            if (!p || p + n > end) break;
            if (memcmp(p, pat, n) == 0) return true;
            ++p;
        }
        return false;
    };
    if (d.empty()) return false;
    switch (kind) {
    case ImageKind::Png:  return !contains(d.data(), "IEND", 4);
    case ImageKind::Jpeg: return !contains(d.data() + 2, "\xFF\xD9", 2);
    case ImageKind::Gif:  return !contains(d.data() + (d.size() > 16 ? d.size() - 16 : 0), "\x3B", 1);
    default:              return false;
    }
}

// ── WIC (PNG, JPG, GIF) ──────────────────────────────────────────────────────

std::wstring WicError(HRESULT hr)
{
    if (hr == E_OUTOFMEMORY || hr == WINCODEC_ERR_INSUFFICIENTBUFFER) return NoMemory();
    static const HRESULT damaged[] = {
        WINCODEC_ERR_BADIMAGE,          WINCODEC_ERR_BADHEADER,          WINCODEC_ERR_BADSTREAMDATA,
        WINCODEC_ERR_FRAMEMISSING,      WINCODEC_ERR_STREAMREAD,         WINCODEC_ERR_UNKNOWNIMAGEFORMAT,
        WINCODEC_ERR_BADMETADATAHEADER, WINCODEC_ERR_COMPONENTNOTFOUND,  HRESULT_FROM_WIN32(ERROR_HANDLE_EOF),
        HRESULT_FROM_WIN32(ERROR_INVALID_DATA),
    };
    for (HRESULT d : damaged)
        if (hr == d) return Damaged();
    wchar_t code[16];
    swprintf_s(code, L"0x%08X", (unsigned)hr);
    return Fmt(Tr(L"Windows cannot decode the image (%1)", L"Windows kann das Bild nicht dekodieren (%1)"), { code });
}

// Decoder für Bytes im Speicher (data muss so lange leben wie der Decoder)
HRESULT OpenWic(const std::vector<uint8_t>& data, ComPtr<IWICImagingFactory>& f, ComPtr<IWICStream>& s,
                ComPtr<IWICBitmapDecoder>& dec)
{
    if (data.empty() || data.size() > 0xFFFFFFFFu) return WINCODEC_ERR_BADIMAGE;
    HRESULT hr = CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&f));
    if (SUCCEEDED(hr)) hr = f->CreateStream(&s);
    if (SUCCEEDED(hr)) hr = s->InitializeFromMemory(const_cast<BYTE*>(data.data()), (DWORD)data.size());
    if (SUCCEEDED(hr)) hr = f->CreateDecoderFromStream(s.Get(), nullptr, WICDecodeMetadataCacheOnDemand, &dec);
    return hr;
}

// CMYK-JPG (Druckvorlagen): ohne Farbprofil direkt umrechnen,
// R = (255 − C)(255 − K) / 255 usw. (ergibt dieselben Werte wie Pillow). Die
// eingebaute Umrechnung von WIC verschiebt die Farben deutlich (Grün
// 10/245/30 wird 0/148/79).
bool ConvertCmyk(IWICBitmapSource* src, std::vector<uint8_t>& px, int& w, int& h, std::wstring& error)
{
    UINT cw = 0, ch = 0;
    HRESULT hr = src->GetSize(&cw, &ch);
    if (FAILED(hr)) {
        error = WicError(hr);
        return false;
    }
    const uint64_t bytes = (uint64_t)cw * ch * 4;
    if (cw == 0 || ch == 0 || cw > INT_MAX / 4 || ch > INT_MAX || bytes > 0xFFFFFFFFull ||
        bytes > (uint64_t)(SIZE_MAX / 2)) {
        error = TooLarge();
        return false;
    }
    try {
        px.resize((size_t)bytes);
    } catch (const std::bad_alloc&) {
        px.clear();
        error = NoMemory();
        return false;
    }
    hr = src->CopyPixels(nullptr, cw * 4, (UINT)bytes, px.data());
    if (FAILED(hr)) {
        px.clear();
        error = WicError(hr);
        return false;
    }
    for (size_t i = 0; i < px.size(); i += 4) {
        uint8_t* p = &px[i];
        const unsigned c = p[0], m = p[1], y = p[2], k = 255u - p[3];
        p[0] = (uint8_t)(((255u - y) * k + 127) / 255);   // B
        p[1] = (uint8_t)(((255u - m) * k + 127) / 255);   // G
        p[2] = (uint8_t)(((255u - c) * k + 127) / 255);   // R
        p[3] = 255;
    }
    w = (int)cw;
    h = (int)ch;
    return true;
}

// Frame als BGRA (vormultipliziert oder gerade), Zeilenabstand w * 4
bool ConvertFrame(IWICImagingFactory* f, IWICBitmapSource* src, bool premul, std::vector<uint8_t>& px, int& w,
                  int& h, std::wstring& error)
{
    WICPixelFormatGUID pf{};
    if (SUCCEEDED(src->GetPixelFormat(&pf)) && pf == GUID_WICPixelFormat32bppCMYK)
        return ConvertCmyk(src, px, w, h, error);
    ComPtr<IWICFormatConverter> conv;
    HRESULT hr = f->CreateFormatConverter(&conv);
    if (SUCCEEDED(hr))
        hr = conv->Initialize(src, premul ? GUID_WICPixelFormat32bppPBGRA : GUID_WICPixelFormat32bppBGRA,
                              WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom);
    UINT cw = 0, ch = 0;
    if (SUCCEEDED(hr)) hr = conv->GetSize(&cw, &ch);
    if (FAILED(hr)) {
        error = WicError(hr);
        return false;
    }
    const uint64_t bytes = (uint64_t)cw * ch * 4;
    if (cw == 0 || ch == 0 || cw > INT_MAX / 4 || ch > INT_MAX || bytes > 0xFFFFFFFFull ||
        bytes > (uint64_t)(SIZE_MAX / 2)) {
        error = TooLarge();
        return false;
    }
    try {
        px.resize((size_t)bytes);
    } catch (const std::bad_alloc&) {
        px.clear();
        error = NoMemory();
        return false;
    }
    hr = conv->CopyPixels(nullptr, cw * 4, (UINT)bytes, px.data());
    if (FAILED(hr)) {
        px.clear();
        error = WicError(hr);
        return false;
    }
    w = (int)cw;
    h = (int)ch;
    return true;
}

// PNG oder JPG (erstes Bild); JPG wird laut EXIF gedreht.
bool DecodeWicStill(const std::vector<uint8_t>& data, ImageKind kind, bool premul, std::vector<uint8_t>& px, int& w,
                    int& h, std::wstring& error)
{
    Converter::ComScope com(false);
    ComPtr<IWICImagingFactory> f;
    ComPtr<IWICStream> s;
    ComPtr<IWICBitmapDecoder> dec;
    ComPtr<IWICBitmapFrameDecode> frame;
    HRESULT hr = OpenWic(data, f, s, dec);
    if (SUCCEEDED(hr)) hr = dec->GetFrame(0, &frame);
    if (FAILED(hr)) {
        error = WicError(hr);
        return false;
    }
    if (!ConvertFrame(f.Get(), frame.Get(), premul, px, w, h, error)) return false;
    if (kind == ImageKind::Jpeg &&
        !Pixels::ApplyOrientation(px, w, h, Pixels::JpegExifOrientation(data.data(), data.size()))) {
        px.clear();
        error = NoMemory();
        return false;
    }
    return true;
}

bool ReadNumber(IWICMetadataQueryReader* q, const wchar_t* name, unsigned& v)
{
    PROPVARIANT pv;
    PropVariantInit(&pv);
    bool ok = false;
    if (q && SUCCEEDED(q->GetMetadataByName(name, &pv))) {
        ok = true;
        switch (pv.vt) {
        case VT_UI1:  v = pv.bVal; break;
        case VT_UI2:  v = pv.uiVal; break;
        case VT_UI4:  v = pv.ulVal; break;
        case VT_BOOL: v = pv.boolVal ? 1u : 0u; break;
        default:      ok = false; break;
        }
    }
    PropVariantClear(&pv);
    return ok;
}

bool ReadBytes(IWICMetadataQueryReader* q, const wchar_t* name, std::vector<uint8_t>& out)
{
    PROPVARIANT pv;
    PropVariantInit(&pv);
    bool ok = false;
    if (q && SUCCEEDED(q->GetMetadataByName(name, &pv)) && pv.vt == (VT_UI1 | VT_VECTOR)) {
        out.assign(pv.caub.pElems, pv.caub.pElems + pv.caub.cElems);
        ok = true;
    }
    PropVariantClear(&pv);
    return ok;
}

// Wiederholungen wie bei WebP (0 = endlos, n = n-mal abspielen) aus dem
// NETSCAPE2.0-Block; dort zählen nur die Wiederholungen nach dem ersten
// Abspielen. Ohne Block: einmal. Davor können andere Anwendungsblöcke
// stehen (etwa XMP), daher alle der Reihe nach ansehen.
int GifLoops(IWICMetadataQueryReader* q)
{
    for (int i = 0; i < 64; ++i) {
        const std::wstring base = L"/[" + std::to_wstring(i) + L"]appext/";
        std::vector<uint8_t> app, d;
        if (!ReadBytes(q, (base + L"Application").c_str(), app)) break;
        if (app.size() != 11 ||
            (memcmp(app.data(), "NETSCAPE2.0", 11) != 0 && memcmp(app.data(), "ANIMEXTS1.0", 11) != 0))
            continue;
        if (!ReadBytes(q, (base + L"Data").c_str(), d)) return 1;
        unsigned n;
        if (d.size() >= 4 && d[0] >= 3 && d[1] == 1) n = d[2] | (d[3] << 8);   // mit Längenbyte
        else if (d.size() >= 3 && d[0] == 1) n = d[1] | (d[2] << 8);
        else return 1;
        return n == 0 ? 0 : (int)n + 1;
    }
    return 1;
}

// Liest ein GIF Bild für Bild und setzt es auf einer Leinwand zusammen.
// COM muss initialisiert sein, solange das Objekt lebt.
class GifReader {
public:
    bool Open(const std::vector<uint8_t>& data, std::wstring& error)
    {
        HRESULT hr = OpenWic(data, m_f, m_s, m_dec);
        UINT count = 0;
        if (SUCCEEDED(hr)) hr = m_dec->GetFrameCount(&count);
        if (SUCCEEDED(hr) && count == 0) hr = WINCODEC_ERR_FRAMEMISSING;
        ComPtr<IWICBitmapFrameDecode> first;
        if (SUCCEEDED(hr)) hr = m_dec->GetFrame(0, &first);
        UINT fw = 0, fh = 0;
        if (SUCCEEDED(hr)) hr = first->GetSize(&fw, &fh);
        if (FAILED(hr)) {
            error = WicError(hr);
            return false;
        }
        m_count = (int)std::min<UINT>(count, INT_MAX);
        unsigned lw = 0, lh = 0;
        ComPtr<IWICMetadataQueryReader> q;
        if (SUCCEEDED(m_dec->GetMetadataQueryReader(&q))) {
            ReadNumber(q.Get(), L"/logscrdesc/Width", lw);
            ReadNumber(q.Get(), L"/logscrdesc/Height", lh);
            m_loops = GifLoops(q.Get());
        }
        // Ragt das erste Bild über die Leinwand hinaus, wächst sie mit (wie in Browsern).
        const Desc d = ReadDesc(first.Get());
        const uint64_t w = std::max<uint64_t>(lw, (uint64_t)d.left + fw), h = std::max<uint64_t>(lh, (uint64_t)d.top + fh);
        if (w == 0 || h == 0 || w > INT_MAX / 4 || h > INT_MAX || w * h * 4 > (uint64_t)(SIZE_MAX / 2)) {
            error = TooLarge();
            return false;
        }
        if (!m_canvas.Init((int)w, (int)h)) {
            error = NoMemory();
            return false;
        }
        m_next = 0;
        return true;
    }

    int Width() const { return m_canvas.Width(); }
    int Height() const { return m_canvas.Height(); }
    int FrameCount() const { return m_count; }
    int LoopCount() const { return m_loops; }

    // Nächstes Bild auf die Leinwand; pixels zeigt auf die Leinwand.
    bool Next(const uint8_t*& pixels, int& durationMs, std::wstring& error)
    {
        if (m_next >= m_count) {
            error = NoSuchFrame();
            return false;
        }
        ComPtr<IWICBitmapFrameDecode> fr;
        const HRESULT hr = m_dec->GetFrame((UINT)m_next, &fr);
        if (FAILED(hr)) {
            error = WicError(hr);
            return false;
        }
        const Desc d = ReadDesc(fr.Get());
        int fw = 0, fh = 0;
        if (!ConvertFrame(m_f.Get(), fr.Get(), false, m_framePx, fw, fh, error)) return false;
        Pixels::GifCanvas::Frame f;
        f.left = d.left;
        f.top = d.top;
        f.width = fw;
        f.height = fh;
        f.disposal = d.disposal;
        f.bgra = m_framePx.data();
        f.stride = (size_t)fw * 4;
        if (!m_canvas.Draw(f)) {
            error = NoMemory();
            return false;
        }
        pixels = m_canvas.Pixels();
        durationMs = d.delayCs * 10;
        ++m_next;
        return true;
    }

    void Reset()
    {
        m_canvas.Reset();
        m_next = 0;
    }

private:
    struct Desc {
        int left = 0, top = 0, disposal = 0, delayCs = 0;
    };
    static Desc ReadDesc(IWICBitmapFrameDecode* fr)
    {
        Desc d;
        ComPtr<IWICMetadataQueryReader> q;
        if (FAILED(fr->GetMetadataQueryReader(&q))) return d;
        unsigned v = 0;
        if (ReadNumber(q.Get(), L"/imgdesc/Left", v)) d.left = (int)v;
        if (ReadNumber(q.Get(), L"/imgdesc/Top", v)) d.top = (int)v;
        if (ReadNumber(q.Get(), L"/grctlext/Disposal", v)) d.disposal = (int)v;
        if (ReadNumber(q.Get(), L"/grctlext/Delay", v)) d.delayCs = (int)v;
        return d;
    }

    ComPtr<IWICImagingFactory> m_f;
    ComPtr<IWICStream>         m_s;
    ComPtr<IWICBitmapDecoder>  m_dec;
    Pixels::GifCanvas          m_canvas;
    std::vector<uint8_t>       m_framePx;
    int m_count = 0, m_loops = 1, m_next = 0;
};

// ── Animationen ──────────────────────────────────────────────────────────────

class WebpAnim : public ImageFile::Anim {
public:
    explicit WebpAnim(WebPAnimDecoder* dec) : m_dec(dec) {}
    ~WebpAnim() override { WebPAnimDecoderDelete(m_dec); }
    bool Next(const uint8_t*& frame, int& rawMs, std::wstring& error) override
    {
        uint8_t* buf = nullptr;
        int timestamp = 0;
        if (!WebPAnimDecoderGetNext(m_dec, &buf, &timestamp) || !buf) {
            error = Tr(L"The frame cannot be decoded", L"Der Frame lässt sich nicht dekodieren");
            return false;
        }
        frame = buf;
        rawMs = timestamp - m_prev;
        m_prev = timestamp;
        return true;
    }
    void Reset() override
    {
        WebPAnimDecoderReset(m_dec);
        m_prev = 0;
    }

private:
    WebPAnimDecoder* m_dec;
    int              m_prev = 0;
};

class GifAnim : public ImageFile::Anim {
public:
    Converter::ComScope com{ false };   // zuerst angelegt, zuletzt aufgeräumt
    GifReader           reader;

    bool Next(const uint8_t*& frame, int& rawMs, std::wstring& error) override
    {
        return reader.Next(frame, rawMs, error);
    }
    void Reset() override { reader.Reset(); }
};

// ── WebP mit geradem Alpha ───────────────────────────────────────────────────

bool AllocBgra(std::vector<uint8_t>& out, int w, int h, std::wstring& error)
{
    const uint64_t bytes = (uint64_t)w * (uint64_t)h * 4;
    if (w <= 0 || h <= 0 || bytes > (uint64_t)(SIZE_MAX / 2)) {
        error = TooLarge();
        return false;
    }
    try {
        out.resize((size_t)bytes);
    } catch (const std::bad_alloc&) {
        error = NoMemory();
        return false;
    }
    return true;
}

using AnimDecPtr = std::unique_ptr<WebPAnimDecoder, void (*)(WebPAnimDecoder*)>;

bool OpenWebpAnim(const std::vector<uint8_t>& data, WEBP_CSP_MODE mode, AnimDecPtr& dec, WebPAnimInfo& info,
                  std::wstring& error)
{
    WebPAnimDecoderOptions opt;
    if (!WebPAnimDecoderOptionsInit(&opt)) {
        error = Tr(L"WebP decoder version mismatch", L"WebP-Dekoder passt nicht");
        return false;
    }
    opt.color_mode = mode;
    opt.use_threads = 1;
    WebPData wd{ data.data(), data.size() };
    dec.reset(WebPAnimDecoderNew(&wd, &opt));
    info = WebPAnimInfo{};
    if (!dec || !WebPAnimDecoderGetInfo(dec.get(), &info) || info.frame_count == 0) {
        error = Tr(L"The animation cannot be read (damaged or not enough memory)",
                   L"Die Animation lässt sich nicht lesen (beschädigt oder zu wenig Speicher)");
        return false;
    }
    return true;
}

bool DecodeWebpStill(const std::vector<uint8_t>& data, int w, int h, WEBP_CSP_MODE mode, std::vector<uint8_t>& out,
                     std::wstring& error)
{
    if (!AllocBgra(out, w, h, error)) return false;
    WebPDecoderConfig config;
    if (!WebPInitDecoderConfig(&config)) {
        error = Tr(L"WebP decoder version mismatch", L"WebP-Dekoder passt nicht");
        return false;
    }
    config.options.use_threads = 1;
    config.output.colorspace = mode;
    config.output.is_external_memory = 1;
    config.output.u.RGBA.rgba = out.data();
    config.output.u.RGBA.stride = w * 4;
    config.output.u.RGBA.size = out.size();
    const VP8StatusCode st = WebPDecode(data.data(), data.size(), &config);
    WebPFreeDecBuffer(&config.output);
    if (st != VP8_STATUS_OK) {
        out.clear();
        error = StatusText(st);
        return false;
    }
    return true;
}

bool DecodeStraightWebp(const std::vector<uint8_t>& data, int frameIndex, std::vector<uint8_t>& out, int& w, int& h,
                        std::wstring& error)
{
    WebPBitstreamFeatures f{};
    const VP8StatusCode st = WebPGetFeatures(data.data(), data.size(), &f);
    if (st != VP8_STATUS_OK) {
        error = StatusText(st);
        return false;
    }
    if (!f.has_animation) {
        if (frameIndex != 0) {
            error = NoSuchFrame();
            return false;
        }
        if (!DecodeWebpStill(data, f.width, f.height, MODE_BGRA, out, error)) return false;
        w = f.width;
        h = f.height;
        return true;
    }
    AnimDecPtr dec(nullptr, WebPAnimDecoderDelete);
    WebPAnimInfo info;
    if (!OpenWebpAnim(data, MODE_BGRA, dec, info, error)) return false;
    uint8_t* buf = nullptr;
    int timestamp = 0;
    for (int i = 0; i <= frameIndex; ++i) {
        if (!WebPAnimDecoderGetNext(dec.get(), &buf, &timestamp) || !buf) {
            error = Tr(L"The frame cannot be decoded", L"Der Frame lässt sich nicht dekodieren");
            return false;
        }
    }
    if (!AllocBgra(out, (int)info.canvas_width, (int)info.canvas_height, error)) return false;
    memcpy(out.data(), buf, out.size());
    w = (int)info.canvas_width;
    h = (int)info.canvas_height;
    return true;
}

bool ForEachWebpFrame(const std::vector<uint8_t>& data,
                      const std::function<bool(const ImageFile::StraightFrame&)>& fn, std::wstring& error)
{
    WebPBitstreamFeatures f{};
    const VP8StatusCode st = WebPGetFeatures(data.data(), data.size(), &f);
    if (st != VP8_STATUS_OK) {
        error = StatusText(st);
        return false;
    }
    if (!f.has_animation) {
        std::vector<uint8_t> px;
        if (!DecodeWebpStill(data, f.width, f.height, MODE_BGRA, px, error)) return false;
        return fn(ImageFile::StraightFrame{ px.data(), f.width, f.height, 0, 1, 0, 0 });
    }
    AnimDecPtr dec(nullptr, WebPAnimDecoderDelete);
    WebPAnimInfo info;
    if (!OpenWebpAnim(data, MODE_BGRA, dec, info, error)) return false;
    int prev = 0;
    for (int i = 0; i < (int)info.frame_count; ++i) {
        uint8_t* buf = nullptr;
        int timestamp = 0;
        if (!WebPAnimDecoderGetNext(dec.get(), &buf, &timestamp) || !buf) {
            error = Tr(L"The frame cannot be decoded", L"Der Frame lässt sich nicht dekodieren");
            return false;
        }
        const ImageFile::StraightFrame fr{ buf, (int)info.canvas_width, (int)info.canvas_height, i,
                                           (int)info.frame_count, std::max(0, timestamp - prev),
                                           (int)info.loop_count };
        prev = timestamp;
        if (!fn(fr)) return false;
    }
    return true;
}

} // namespace

// ── ImageFile ────────────────────────────────────────────────────────────────

ImageKind ImageFile::Sniff(const uint8_t* d, size_t n)
{
    static const uint8_t png[8] = { 0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A };
    static const uint8_t jp2[12] = { 0, 0, 0, 12, 'j', 'P', ' ', ' ', 0x0D, 0x0A, 0x87, 0x0A };
    if (!d) return ImageKind::None;
    if (n >= 12 && memcmp(d, "RIFF", 4) == 0 && memcmp(d + 8, "WEBP", 4) == 0) return ImageKind::WebP;
    if (n >= 8 && memcmp(d, png, 8) == 0) return ImageKind::Png;
    if (n >= 3 && d[0] == 0xFF && d[1] == 0xD8 && d[2] == 0xFF) return ImageKind::Jpeg;
    if (n >= 6 && (memcmp(d, "GIF87a", 6) == 0 || memcmp(d, "GIF89a", 6) == 0)) return ImageKind::Gif;
    if (n >= 12 && memcmp(d, jp2, 12) == 0) return ImageKind::Jp2;
    if (n >= 4 && d[0] == 0xFF && d[1] == 0x4F && d[2] == 0xFF && d[3] == 0x51) return ImageKind::Jp2;   // Codestream
    if (GcnBanner::IsBanner(d, n)) return ImageKind::Bnr;
    return ImageKind::None;
}

const wchar_t* ImageFile::KindName(ImageKind k)
{
    switch (k) {
    case ImageKind::WebP: return L"WebP";
    case ImageKind::Png:  return L"PNG";
    case ImageKind::Jpeg: return L"JPG";
    case ImageKind::Gif:  return L"GIF";
    case ImageKind::Jp2:  return L"JPEG 2000";
    case ImageKind::Bnr:  return Tr(L"GameCube banner", L"GameCube-Banner");
    default:              return L"";
    }
}

std::unique_ptr<ImageFile> ImageFile::LoadFile(const std::wstring& path, Status& status, std::wstring& error)
{
    std::vector<uint8_t> data;
    if (!ReadWholeFile(path, data, error)) {
        status = Status::Error;
        return nullptr;
    }
    return LoadMemory(std::move(data), status, error);
}

std::unique_ptr<ImageFile> ImageFile::LoadMemory(std::vector<uint8_t> data, Status& status, std::wstring& error)
{
    error.clear();
    const ImageKind kind = Sniff(data.data(), data.size());
    if (kind == ImageKind::None) {
        status = Status::Unsupported;
        return nullptr;
    }
    std::unique_ptr<ImageFile> img(new ImageFile());
    img->m_kind = kind;
    img->m_data = std::move(data);
    bool ok = false;
    try {
        switch (kind) {
        case ImageKind::WebP: ok = img->LoadWebp(error); break;
        case ImageKind::Gif:  ok = img->LoadGif(error); break;
        default:              ok = img->LoadStill(error); break;
        }
    } catch (const std::bad_alloc&) {
        ok = false;
        error = NoMemory();
    }
    if (!ok) {
        status = Status::Error;
        if (error.empty()) error = Damaged();
        return nullptr;
    }
    img->m_incomplete = LooksTruncated(kind, img->m_data);
    status = Status::Ok;
    return img;
}

ImageFile::~ImageFile() = default;

bool ImageFile::LoadWebp(std::wstring& error)
{
    WebPBitstreamFeatures f{};
    const VP8StatusCode st = WebPGetFeatures(m_data.data(), m_data.size(), &f);
    if (st != VP8_STATUS_OK) {
        error = StatusText(st);
        return false;
    }
    m_width = f.width;
    m_height = f.height;
    m_hasAlpha = f.has_alpha != 0;
    if (!f.has_animation) {
        // Dateiinhalt bleibt erhalten: Umwandeln nach PNG dekodiert ihn
        // erneut mit nicht vormultipliziertem Alpha (verlustfrei).
        if (!DecodeWebpStill(m_data, m_width, m_height, MODE_bgrA, m_pixels, error)) return false;
        m_frame = m_pixels.data();
        return true;
    }
    AnimDecPtr dec(nullptr, WebPAnimDecoderDelete);
    WebPAnimInfo info;
    if (!OpenWebpAnim(m_data, MODE_bgrA, dec, info, error)) return false;
    m_width = (int)info.canvas_width;
    m_height = (int)info.canvas_height;
    m_frameCount = (int)info.frame_count;
    m_loopCount = (int)info.loop_count;
    // Die Leinwand beginnt durchsichtig; Frames müssen sie nicht ganz füllen.
    m_hasAlpha = true;
    return StartAnimation(std::make_unique<WebpAnim>(dec.release()), error);
}

bool ImageFile::LoadGif(std::wstring& error)
{
    auto anim = std::make_unique<GifAnim>();
    if (!anim->reader.Open(m_data, error)) return false;
    m_width = anim->reader.Width();
    m_height = anim->reader.Height();
    m_frameCount = anim->reader.FrameCount();
    m_loopCount = anim->reader.LoopCount();
    m_hasAlpha = true;
    if (!StartAnimation(std::move(anim), error)) return false;
    if (!m_anim) m_hasAlpha = !Converter::IsOpaque(m_frame, m_width, m_height, Stride());
    return true;
}

bool ImageFile::LoadStill(std::wstring& error)
{
    bool ok;
    if (m_kind == ImageKind::Jp2)
        ok = Jpeg2000::Decode(m_data.data(), m_data.size(), true, m_pixels, m_width, m_height, error);
    else if (m_kind == ImageKind::Bnr)
        ok = GcnBanner::Decode(m_data.data(), m_data.size(), true, m_pixels, m_width, m_height, error);
    else
        ok = DecodeWicStill(m_data, m_kind, true, m_pixels, m_width, m_height, error);
    if (!ok) return false;
    m_frame = m_pixels.data();
    m_hasAlpha = m_kind != ImageKind::Jpeg && !Converter::IsOpaque(m_frame, m_width, m_height, Stride());
    return true;
}

bool ImageFile::StartAnimation(std::unique_ptr<Anim> anim, std::wstring& error)
{
    m_anim = std::move(anim);
    m_frameIndex = -1;
    if (!NextFrame(error)) {
        if (error.empty())
            error = Tr(L"The first frame cannot be decoded", L"Der erste Frame lässt sich nicht dekodieren");
        m_anim.reset();
        return false;
    }
    if (m_frameCount == 1) {
        // Nur ein Frame: wie ein Standbild behandeln, Decoder freigeben.
        try {
            m_pixels.assign(m_frame, m_frame + Stride() * (size_t)m_height);
        } catch (const std::bad_alloc&) {
            error = NoMemory();
            m_anim.reset();
            return false;
        }
        m_anim.reset();
        m_frame = m_pixels.data();
        m_durationMs = 0;
        m_frameIndex = 0;
    }
    return true;
}

bool ImageFile::NextFrame(std::wstring& error)
{
    const uint8_t* frame = nullptr;
    int ms = 0;
    if (!m_anim->Next(frame, ms, error)) return false;
    m_frame = frame;
    m_durationMs = ms <= 10 ? 100 : ms;
    ++m_frameIndex;
    return true;
}

bool ImageFile::Advance()
{
    if (!m_anim) return false;
    std::wstring error;
    if (m_frameIndex + 1 < m_frameCount) {
        if (NextFrame(error)) return true;
        // Rest der Datei unlesbar (etwa abgeschnitten): mit den lesbaren
        // Frames weiter, wie Browser es tun.
        m_incomplete = true;
        if (m_frameIndex < 1) return false;
        m_frameCount = m_frameIndex + 1;
    }
    ++m_loopsDone;
    if (m_loopCount > 0 && m_loopsDone >= m_loopCount) return false;
    m_anim->Reset();
    m_frameIndex = -1;
    return NextFrame(error);
}

bool ImageFile::DecodeStraight(const std::vector<uint8_t>& data, int frameIndex, std::vector<uint8_t>& out, int& w,
                               int& h, std::wstring& error)
{
    out.clear();
    w = h = 0;
    const ImageKind kind = Sniff(data.data(), data.size());
    try {
        if (kind == ImageKind::WebP) return DecodeStraightWebp(data, frameIndex, out, w, h, error);
        if (kind == ImageKind::Gif) {
            Converter::ComScope com(false);
            GifReader r;
            if (!r.Open(data, error)) return false;
            if (frameIndex < 0 || frameIndex >= r.FrameCount()) {
                error = NoSuchFrame();
                return false;
            }
            const uint8_t* px = nullptr;
            int ms = 0;
            for (int i = 0; i <= frameIndex; ++i)
                if (!r.Next(px, ms, error)) return false;
            out.assign(px, px + (size_t)r.Width() * r.Height() * 4);
            w = r.Width();
            h = r.Height();
            return true;
        }
        if (kind == ImageKind::None) {
            error = Tr(L"Unknown image format", L"Unbekanntes Bildformat");
            return false;
        }
        if (frameIndex != 0) {
            error = NoSuchFrame();
            return false;
        }
        if (kind == ImageKind::Jp2) return Jpeg2000::Decode(data.data(), data.size(), false, out, w, h, error);
        if (kind == ImageKind::Bnr) return GcnBanner::Decode(data.data(), data.size(), false, out, w, h, error);
        return DecodeWicStill(data, kind, false, out, w, h, error);
    } catch (const std::bad_alloc&) {
        out.clear();
        w = h = 0;
        error = NoMemory();
        return false;
    }
}

bool ImageFile::ForEachStraightFrame(const std::vector<uint8_t>& data,
                                     const std::function<bool(const StraightFrame&)>& fn, std::wstring& error)
{
    error.clear();
    const ImageKind kind = Sniff(data.data(), data.size());
    if (kind == ImageKind::WebP) return ForEachWebpFrame(data, fn, error);
    if (kind == ImageKind::Gif) {
        Converter::ComScope com(false);
        GifReader r;
        if (!r.Open(data, error)) return false;
        for (int i = 0; i < r.FrameCount(); ++i) {
            const uint8_t* px = nullptr;
            int ms = 0;
            if (!r.Next(px, ms, error)) {
                if (i == 0) return false;
                error.clear();   // Rest unlesbar (abgeschnitten): die lesbaren Frames reichen
                return true;
            }
            if (!fn(StraightFrame{ px, r.Width(), r.Height(), i, r.FrameCount(), ms, r.LoopCount() })) return false;
        }
        return true;
    }
    std::vector<uint8_t> px;
    int w = 0, h = 0;
    if (!DecodeStraight(data, 0, px, w, h, error)) return false;
    return fn(StraightFrame{ px.data(), w, h, 0, 1, 0, 0 });
}
