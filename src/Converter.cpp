/**
 * WebpTC — Total Commander WLX plugin for viewing WebP images.
 *
 * Copyright (c) 2026 LordDog
 * Open source — feel free to use, modify, and distribute.
 * Credits are appreciated but not required.
 */
#include "Converter.h"
#include "Jpeg2000.h"
#include "Lang.h"
#include "ImageFile.h"
#include <windows.h>
#include <objidl.h>
#include <wincodec.h>
#include <wrl/client.h>
#include <algorithm>
#include <cstring>
#include <cwctype>
#include <new>

using Lang::Fmt;
using Lang::Tr;
using Microsoft::WRL::ComPtr;

namespace Converter {

namespace {

// Reihenfolge wie enum Format
const FormatInfo kFormats[kFormatCount] = {
    { Format::Png, L"png", L"PNG", L"png", L"*.png", L"png", false },
    { Format::Jpeg, L"jpg", L"JPG", L"jpg", L"*.jpg;*.jpeg", L"jpg;jpeg;jpe;jfif", true },
    { Format::Jp2, L"jp2", L"JPEG 2000", L"jp2", L"*.jp2", L"jp2", true },
    { Format::Gif, L"gif", L"GIF", L"gif", L"*.gif", L"gif", false },
};

std::wstring LowerText(std::wstring s)
{
    for (auto& c : s) c = (wchar_t)std::towlower(c);
    return s;
}

} // namespace

const FormatInfo& Info(Format f)
{
    const int i = (int)f;
    return kFormats[i >= 0 && i < kFormatCount ? i : 0];
}

bool FormatFromKey(const std::wstring& key, Format& f)
{
    const std::wstring k = LowerText(key);
    for (const FormatInfo& fi : kFormats)
        if (k == fi.key) {
            f = fi.fmt;
            return true;
        }
    return false;
}

bool ExtensionFits(Format f, const std::wstring& ext)
{
    const std::wstring e = LowerText(ext);
    if (e.empty()) return false;
    const std::wstring list = std::wstring(Info(f).extensions) + L";";
    size_t start = 0;
    for (size_t semi; (semi = list.find(L';', start)) != std::wstring::npos; start = semi + 1)
        if (list.compare(start, semi - start, e) == 0 && semi - start == e.size()) return true;
    return false;
}

ComScope::ComScope(bool multithreaded)
{
    // S_FALSE (schon initialisiert) muss ebenfalls ausgeglichen werden.
    const HRESULT hr = CoInitializeEx(nullptr, multithreaded ? COINIT_MULTITHREADED : COINIT_APARTMENTTHREADED);
    m_uninit = SUCCEEDED(hr);
}

ComScope::~ComScope()
{
    if (m_uninit) CoUninitialize();
}

namespace {

// IStream in einen std::vector: wächst ohne ständiges Umkopieren (wichtig
// bei großen PNG-Dateien).
class VectorStream final : public IStream {
public:
    std::vector<uint8_t> data;

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override
    {
        if (!ppv) return E_POINTER;
        if (riid == __uuidof(IUnknown) || riid == __uuidof(IStream) || riid == __uuidof(ISequentialStream)) {
            *ppv = static_cast<IStream*>(this);
            AddRef();
            return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return (ULONG)InterlockedIncrement(&m_refs); }
    ULONG STDMETHODCALLTYPE Release() override
    {
        const LONG r = InterlockedDecrement(&m_refs);
        if (r == 0) delete this;
        return (ULONG)r;
    }

    HRESULT STDMETHODCALLTYPE Read(void* pv, ULONG cb, ULONG* pcbRead) override
    {
        const size_t avail = m_pos < data.size() ? data.size() - m_pos : 0;
        const size_t n = std::min<size_t>(cb, avail);
        if (n) memcpy(pv, data.data() + m_pos, n);
        m_pos += n;
        if (pcbRead) *pcbRead = (ULONG)n;
        return n == cb ? S_OK : S_FALSE;
    }
    HRESULT STDMETHODCALLTYPE Write(const void* pv, ULONG cb, ULONG* pcbWritten) override
    {
        try {
            if (m_pos + cb > data.size()) {
                if (m_pos + cb > data.capacity()) data.reserve(std::max<size_t>(m_pos + cb, data.capacity() * 2));
                data.resize(m_pos + cb);
            }
        } catch (const std::bad_alloc&) {
            return STG_E_MEDIUMFULL;
        }
        memcpy(data.data() + m_pos, pv, cb);
        m_pos += cb;
        if (pcbWritten) *pcbWritten = cb;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE Seek(LARGE_INTEGER move, DWORD origin, ULARGE_INTEGER* newPos) override
    {
        LONGLONG base = origin == STREAM_SEEK_SET ? 0 : origin == STREAM_SEEK_CUR ? (LONGLONG)m_pos
                                                                                   : (LONGLONG)data.size();
        if (origin > STREAM_SEEK_END) return STG_E_INVALIDFUNCTION;
        const LONGLONG p = base + move.QuadPart;
        if (p < 0) return STG_E_INVALIDFUNCTION;
        m_pos = (size_t)p;
        if (newPos) newPos->QuadPart = (ULONGLONG)p;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE SetSize(ULARGE_INTEGER size) override
    {
        try {
            data.resize((size_t)size.QuadPart);
        } catch (const std::bad_alloc&) {
            return STG_E_MEDIUMFULL;
        }
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE CopyTo(IStream*, ULARGE_INTEGER, ULARGE_INTEGER*, ULARGE_INTEGER*) override
    {
        return E_NOTIMPL;
    }
    HRESULT STDMETHODCALLTYPE Commit(DWORD) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE Revert() override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE LockRegion(ULARGE_INTEGER, ULARGE_INTEGER, DWORD) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE UnlockRegion(ULARGE_INTEGER, ULARGE_INTEGER, DWORD) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE Stat(STATSTG* st, DWORD) override
    {
        if (!st) return STG_E_INVALIDPOINTER;
        memset(st, 0, sizeof(*st));
        st->type = STGTY_STREAM;
        st->cbSize.QuadPart = data.size();
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE Clone(IStream**) override { return E_NOTIMPL; }

private:
    LONG   m_refs = 1;
    size_t m_pos = 0;
};

std::wstring HrText(const wchar_t* what, HRESULT hr)
{
    if (hr == E_OUTOFMEMORY || hr == STG_E_MEDIUMFULL || hr == WINCODEC_ERR_INSUFFICIENTBUFFER)
        return Tr(L"Not enough memory", L"Nicht genug Speicher");
    wchar_t code[16];
    swprintf_s(code, L"0x%08X", (unsigned)hr);
    return Fmt(Tr(L"%1 failed (%2)", L"%1 fehlgeschlagen (%2)"), { what, code });
}

bool CreateFactory(ComPtr<IWICImagingFactory>& f, std::wstring& error)
{
    const HRESULT hr = CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&f));
    if (FAILED(hr)) error = HrText(Tr(L"Starting the Windows image codecs", L"Start der Windows-Bildcodecs"), hr);
    return SUCCEEDED(hr);
}

// Zeile y (Breite w) im Zielformat in dst schreiben.
using RowFn = void (*)(const uint8_t* src, int w, uint8_t* dst);

void RowFlattenOnWhite(const uint8_t* s, int w, uint8_t* d)
{
    for (int x = 0; x < w; ++x, s += 4, d += 3) {
        const unsigned add = 255u - s[3];
        d[0] = (uint8_t)std::min(255u, s[0] + add);
        d[1] = (uint8_t)std::min(255u, s[1] + add);
        d[2] = (uint8_t)std::min(255u, s[2] + add);
    }
}

void RowDropAlpha(const uint8_t* s, int w, uint8_t* d)
{
    for (int x = 0; x < w; ++x, s += 4, d += 3) {
        d[0] = s[0];
        d[1] = s[1];
        d[2] = s[2];
    }
}

// Bild in Blöcken schreiben: kein zweiter Puffer in voller Größe, und kein
// WritePixels-Aufruf über 4 GiB.
HRESULT WriteRows(IWICBitmapFrameEncode* frame, const uint8_t* px, int w, int h, size_t stride, RowFn convert)
{
    if (!convert) {
        const int rowsPerCall = (int)std::max<size_t>(1, ((size_t)256 << 20) / stride);
        for (int y = 0; y < h; y += rowsPerCall) {
            const int n = std::min(rowsPerCall, h - y);
            const HRESULT hr = frame->WritePixels((UINT)n, (UINT)stride, (UINT)(stride * n),
                                                  const_cast<BYTE*>(px + stride * (size_t)y));
            if (FAILED(hr)) return hr;
        }
        return S_OK;
    }
    const size_t outStride = ((size_t)w * 3 + 3) & ~(size_t)3;
    const int rowsPerCall = (int)std::max<size_t>(1, ((size_t)8 << 20) / outStride);
    std::vector<uint8_t> buf;
    try {
        buf.resize(outStride * (size_t)std::min(rowsPerCall, h));
    } catch (const std::bad_alloc&) {
        return E_OUTOFMEMORY;
    }
    for (int y = 0; y < h; y += rowsPerCall) {
        const int n = std::min(rowsPerCall, h - y);
        for (int i = 0; i < n; ++i) convert(px + stride * (size_t)(y + i), w, buf.data() + outStride * (size_t)i);
        const HRESULT hr = frame->WritePixels((UINT)n, (UINT)outStride, (UINT)(outStride * n), buf.data());
        if (FAILED(hr)) return hr;
    }
    return S_OK;
}

bool Encode(const GUID& container, const uint8_t* px, int w, int h, size_t stride, const WICPixelFormatGUID& format,
            RowFn convert, float jpegQuality, std::vector<uint8_t>& out, std::wstring& error)
{
    out.clear();
    if (!px || w <= 0 || h <= 0) {
        error = Tr(L"No image", L"Kein Bild");
        return false;
    }
    ComPtr<IWICImagingFactory> f;
    if (!CreateFactory(f, error)) return false;

    ComPtr<VectorStream> stream;
    stream.Attach(new (std::nothrow) VectorStream());
    if (!stream) {
        error = Tr(L"Not enough memory", L"Nicht genug Speicher");
        return false;
    }
    const wchar_t* step = Tr(L"Encoding", L"Kodieren");
    ComPtr<IWICBitmapEncoder> enc;
    ComPtr<IWICBitmapFrameEncode> frame;
    ComPtr<IPropertyBag2> bag;
    HRESULT hr = f->CreateEncoder(container, nullptr, &enc);
    if (SUCCEEDED(hr)) hr = enc->Initialize(stream.Get(), WICBitmapEncoderNoCache);
    if (SUCCEEDED(hr)) hr = enc->CreateNewFrame(&frame, &bag);
    if (SUCCEEDED(hr) && jpegQuality >= 0.0f && bag) {
        PROPBAG2 opt{};
        opt.pstrName = const_cast<LPOLESTR>(L"ImageQuality");
        VARIANT v;
        VariantInit(&v);
        v.vt = VT_R4;
        v.fltVal = jpegQuality;
        hr = bag->Write(1, &opt, &v);
    }
    if (SUCCEEDED(hr)) hr = frame->Initialize(bag.Get());
    if (SUCCEEDED(hr)) hr = frame->SetSize((UINT)w, (UINT)h);
    WICPixelFormatGUID pf = format;
    if (SUCCEEDED(hr)) hr = frame->SetPixelFormat(&pf);
    if (SUCCEEDED(hr) && pf != format) {
        // Der Encoder will ein anderes Pixelformat: lieber abbrechen als
        // falsche Farben schreiben.
        error = Tr(L"The encoder does not accept this pixel format", L"Der Encoder nimmt dieses Pixelformat nicht an");
        return false;
    }
    if (SUCCEEDED(hr)) hr = WriteRows(frame.Get(), px, w, h, stride, convert);
    if (SUCCEEDED(hr)) hr = frame->Commit();
    if (SUCCEEDED(hr)) hr = enc->Commit();
    if (FAILED(hr)) {
        error = HrText(step, hr);
        return false;
    }
    out.swap(stream->data);
    return true;
}

} // namespace

void FlattenOnWhite(const uint8_t* premulBgra, int w, int h, size_t stride, std::vector<uint8_t>& bgr,
                    size_t& bgrStride)
{
    bgrStride = ((size_t)w * 3 + 3) & ~(size_t)3;
    bgr.assign(bgrStride * (size_t)h, 0);
    for (int y = 0; y < h; ++y)
        RowFlattenOnWhite(premulBgra + stride * (size_t)y, w, bgr.data() + bgrStride * (size_t)y);
}

bool IsOpaque(const uint8_t* bgra, int w, int h, size_t stride)
{
    for (int y = 0; y < h; ++y) {
        const uint8_t* p = bgra + stride * (size_t)y + 3;
        for (int x = 0; x < w; ++x, p += 4)
            if (*p != 255) return false;
    }
    return true;
}

bool EncodeJpeg(const uint8_t* premulBgra, int w, int h, size_t stride, int quality, std::vector<uint8_t>& out,
                std::wstring& error)
{
    const float q = (float)std::clamp(quality, 1, 100) / 100.0f;
    return Encode(GUID_ContainerFormatJpeg, premulBgra, w, h, stride, GUID_WICPixelFormat24bppBGR,
                  RowFlattenOnWhite, q, out, error);
}

bool EncodePng(const uint8_t* straightBgra, int w, int h, size_t stride, bool opaque, std::vector<uint8_t>& out,
               std::wstring& error)
{
    if (opaque)
        return Encode(GUID_ContainerFormatPng, straightBgra, w, h, stride, GUID_WICPixelFormat24bppBGR, RowDropAlpha,
                      -1.0f, out, error);
    return Encode(GUID_ContainerFormatPng, straightBgra, w, h, stride, GUID_WICPixelFormat32bppBGRA, nullptr, -1.0f,
                  out, error);
}

bool EncodeJp2(const uint8_t* straightBgra, int w, int h, size_t stride, bool opaque, int quality,
               std::vector<uint8_t>& out, std::wstring& error)
{
    return Jpeg2000::Encode(straightBgra, w, h, stride, !opaque, Jpeg2000::ForQuality(quality), out, error);
}

bool DecodeJp2(const std::vector<uint8_t>& bytes, bool premultiplied, std::vector<uint8_t>& pixels, int& w, int& h,
               std::wstring& error)
{
    return Jpeg2000::Decode(bytes.data(), bytes.size(), premultiplied, pixels, w, h, error);
}

// ── GIF ──────────────────────────────────────────────────────────────────────

struct GifWriter::Impl {
    ComPtr<IWICImagingFactory> f;
    ComPtr<VectorStream>       stream;
    ComPtr<IWICBitmapEncoder>  enc;
    int                        w = 0, h = 0;
    bool                       animated = false;
    int                        frames = 0;
};

GifWriter::GifWriter() = default;
GifWriter::~GifWriter() = default;

int GifWriter::DelayCs(int durationMs)
{
    if (durationMs <= 0) return 0;
    int cs = (durationMs + 5) / 10;
    if (durationMs > 10 && cs < 2) cs = 2;   // 1/100 s würden Browser als 100 ms zeigen
    return std::min(cs, 65535);
}

int GifWriter::NetscapeLoops(int webpLoopCount)
{
    if (webpLoopCount <= 0) return 0;    // endlos
    if (webpLoopCount == 1) return -1;   // einmal: ohne Block
    return std::min(webpLoopCount - 1, 65535);
}

namespace {

HRESULT SetMeta(IWICMetadataQueryWriter* w, const wchar_t* name, PROPVARIANT& v)
{
    return w->SetMetadataByName(name, &v);
}

} // namespace

bool GifWriter::Begin(int w, int h, bool animated, int loopCount, std::wstring& error)
{
    m.reset();
    if (w <= 0 || h <= 0) {
        error = Tr(L"No image", L"Kein Bild");
        return false;
    }
    if (w > 65535 || h > 65535) {
        error = Tr(L"GIF allows at most 65535 pixels per side", L"GIF erlaubt höchstens 65535 Pixel je Seite");
        return false;
    }
    auto impl = std::make_unique<Impl>();
    if (!CreateFactory(impl->f, error)) return false;
    impl->stream.Attach(new (std::nothrow) VectorStream());
    if (!impl->stream) {
        error = Tr(L"Not enough memory", L"Nicht genug Speicher");
        return false;
    }
    impl->w = w;
    impl->h = h;
    impl->animated = animated;
    HRESULT hr = impl->f->CreateEncoder(GUID_ContainerFormatGif, nullptr, &impl->enc);
    if (SUCCEEDED(hr)) hr = impl->enc->Initialize(impl->stream.Get(), WICBitmapEncoderNoCache);
    const int loops = animated ? NetscapeLoops(loopCount) : -1;
    if (SUCCEEDED(hr) && loops >= 0) {
        // Wiederholungen: Anwendungsblock "NETSCAPE2.0" mit Unterblock
        // { 1, Anzahl (little endian) }; die Bytes enthalten die Blocklängen.
        ComPtr<IWICMetadataQueryWriter> mw;
        hr = impl->enc->GetMetadataQueryWriter(&mw);
        PROPVARIANT v;
        PropVariantInit(&v);
        static const char app[] = "NETSCAPE2.0";
        v.vt = VT_UI1 | VT_VECTOR;
        v.caub.cElems = 11;
        v.caub.pElems = (UCHAR*)app;
        if (SUCCEEDED(hr)) hr = SetMeta(mw.Get(), L"/appext/Application", v);
        UCHAR data[5] = { 3, 1, (UCHAR)(loops & 0xFF), (UCHAR)((loops >> 8) & 0xFF), 0 };
        v.caub.cElems = 5;
        v.caub.pElems = data;
        if (SUCCEEDED(hr)) hr = SetMeta(mw.Get(), L"/appext/Data", v);
    }
    if (FAILED(hr)) {
        error = HrText(Tr(L"GIF encoding", L"GIF-Kodierung"), hr);
        return false;
    }
    m = std::move(impl);
    return true;
}

bool GifWriter::AddFrame(const uint8_t* px, size_t stride, int durationMs, std::wstring& error)
{
    if (!m || !px) {
        error = Tr(L"No image", L"Kein Bild");
        return false;
    }
    const int w = m->w, h = m->h;
    if (stride * (uint64_t)h > 0xFFFFFFFFu) {
        error = Tr(L"The image is too large", L"Das Bild ist zu groß");
        return false;
    }
    // Gibt es (fast) durchsichtige Pixel? Nur dann eine Palettenfarbe dafür.
    bool transparent = false;
    for (int y = 0; y < h && !transparent; ++y) {
        const uint8_t* p = px + stride * (size_t)y + 3;
        for (int x = 0; x < w; ++x, p += 4)
            if (*p < 128) {
                transparent = true;
                break;
            }
    }
    IWICImagingFactory* f = m->f.Get();
    ComPtr<IWICBitmap> bmp;
    ComPtr<IWICPalette> pal;
    ComPtr<IWICFormatConverter> conv;
    ComPtr<IWICBitmapFrameEncode> frame;
    ComPtr<IPropertyBag2> bag;
    ComPtr<IWICMetadataQueryWriter> meta;
    HRESULT hr = f->CreateBitmapFromMemory((UINT)w, (UINT)h, GUID_WICPixelFormat32bppBGRA, (UINT)stride,
                                           (UINT)(stride * (size_t)h), const_cast<BYTE*>(px), &bmp);
    // Bestmögliche Palette für dieses Bild, bei Bedarf mit einer
    // durchsichtigen Farbe (dann 255 Farben + durchsichtig).
    if (SUCCEEDED(hr)) hr = f->CreatePalette(&pal);
    if (SUCCEEDED(hr)) hr = pal->InitializeFromBitmap(bmp.Get(), 256, transparent ? TRUE : FALSE);
    UINT transIndex = 0;
    if (SUCCEEDED(hr) && transparent) {
        WICColor colors[256] = {};
        UINT count = 0;
        hr = pal->GetColors(256, colors, &count);
        bool found = false;
        for (UINT i = 0; SUCCEEDED(hr) && i < count && !found; ++i)
            if ((colors[i] >> 24) == 0) {
                transIndex = i;
                found = true;
            }
        if (SUCCEEDED(hr) && !found) transparent = false;
    }
    // Fehlerverteilung (Floyd-Steinberg): Verläufe ohne harte Stufen
    if (SUCCEEDED(hr)) hr = f->CreateFormatConverter(&conv);
    if (SUCCEEDED(hr))
        hr = conv->Initialize(bmp.Get(), GUID_WICPixelFormat8bppIndexed, WICBitmapDitherTypeErrorDiffusion, pal.Get(),
                              50.0, WICBitmapPaletteTypeCustom);
    if (SUCCEEDED(hr)) hr = m->enc->CreateNewFrame(&frame, &bag);
    if (SUCCEEDED(hr)) hr = frame->Initialize(bag.Get());
    if (SUCCEEDED(hr)) hr = frame->SetSize((UINT)w, (UINT)h);
    WICPixelFormatGUID pf = GUID_WICPixelFormat8bppIndexed;
    if (SUCCEEDED(hr)) hr = frame->SetPixelFormat(&pf);
    if (SUCCEEDED(hr) && pf != GUID_WICPixelFormat8bppIndexed) {
        error = Tr(L"The encoder does not accept this pixel format", L"Der Encoder nimmt dieses Pixelformat nicht an");
        return false;
    }
    if (SUCCEEDED(hr)) hr = frame->SetPalette(pal.Get());
    if (SUCCEEDED(hr) && (m->animated || transparent)) {
        hr = frame->GetMetadataQueryWriter(&meta);
        PROPVARIANT v;
        PropVariantInit(&v);
        if (SUCCEEDED(hr) && m->animated) {
            v.vt = VT_UI2;
            v.uiVal = (USHORT)DelayCs(durationMs);
            hr = SetMeta(meta.Get(), L"/grctlext/Delay", v);
            // Vor dem nächsten Bild löschen: jedes Bild deckt die ganze Fläche
            // ab, durchsichtige Stellen sollen das vorige nicht zeigen.
            v.vt = VT_UI1;
            v.bVal = 2;
            if (SUCCEEDED(hr)) hr = SetMeta(meta.Get(), L"/grctlext/Disposal", v);
        }
        if (SUCCEEDED(hr) && transparent) {
            v.vt = VT_BOOL;
            v.boolVal = VARIANT_TRUE;
            hr = SetMeta(meta.Get(), L"/grctlext/TransparencyFlag", v);
            v.vt = VT_UI1;
            v.bVal = (UCHAR)transIndex;
            if (SUCCEEDED(hr)) hr = SetMeta(meta.Get(), L"/grctlext/TransparentColorIndex", v);
        }
    }
    if (SUCCEEDED(hr)) hr = frame->WriteSource(conv.Get(), nullptr);
    if (SUCCEEDED(hr)) hr = frame->Commit();
    if (FAILED(hr)) {
        error = HrText(Tr(L"GIF encoding", L"GIF-Kodierung"), hr);
        return false;
    }
    ++m->frames;
    return true;
}

bool GifWriter::Finish(std::vector<uint8_t>& out, std::wstring& error)
{
    out.clear();
    if (!m || m->frames == 0) {
        error = Tr(L"No image", L"Kein Bild");
        return false;
    }
    const HRESULT hr = m->enc->Commit();
    if (FAILED(hr)) {
        m.reset();
        error = HrText(Tr(L"GIF encoding", L"GIF-Kodierung"), hr);
        return false;
    }
    out.swap(m->stream->data);
    m.reset();
    return true;
}

bool EncodeGifFromFile(const std::vector<uint8_t>& file, const std::function<bool()>& cancel,
                       std::vector<uint8_t>& out, std::wstring& error)
{
    out.clear();
    GifWriter gif;
    bool cancelled = false;
    std::wstring frameError;
    const bool ok = ImageFile::ForEachStraightFrame(
        file,
        [&](const ImageFile::StraightFrame& f) {
            if (cancel && cancel()) {
                cancelled = true;
                return false;
            }
            if (f.index == 0 && !gif.Begin(f.width, f.height, f.count > 1, f.loopCount, frameError)) return false;
            return gif.AddFrame(f.pixels, (size_t)f.width * 4, f.durationMs, frameError);
        },
        error);
    if (cancelled) {
        error.clear();
        return false;
    }
    if (!ok) {
        if (error.empty()) error = frameError;
        return false;
    }
    return gif.Finish(out, error);
}

bool Decode(const std::vector<uint8_t>& bytes, bool premultiplied, std::vector<uint8_t>& pixels, int& w, int& h,
            std::wstring& error, unsigned frameIndex, unsigned* frameCount)
{
    pixels.clear();
    w = h = 0;
    if (frameCount) *frameCount = 0;
    ComPtr<IWICImagingFactory> f;
    if (!CreateFactory(f, error)) return false;
    if (bytes.empty() || bytes.size() > 0xFFFFFFFFu) {
        error = Tr(L"No image data", L"Keine Bilddaten");
        return false;
    }
    const wchar_t* step = Tr(L"Decoding", L"Dekodieren");
    ComPtr<IWICStream> stream;
    ComPtr<IWICBitmapDecoder> dec;
    ComPtr<IWICBitmapFrameDecode> frame;
    ComPtr<IWICFormatConverter> conv;
    HRESULT hr = f->CreateStream(&stream);
    if (SUCCEEDED(hr)) hr = stream->InitializeFromMemory(const_cast<BYTE*>(bytes.data()), (DWORD)bytes.size());
    if (SUCCEEDED(hr)) hr = f->CreateDecoderFromStream(stream.Get(), nullptr, WICDecodeMetadataCacheOnDemand, &dec);
    UINT count = 0;
    if (SUCCEEDED(hr)) hr = dec->GetFrameCount(&count);
    if (SUCCEEDED(hr) && frameCount) *frameCount = count;
    if (SUCCEEDED(hr) && frameIndex >= count) hr = WINCODEC_ERR_FRAMEMISSING;
    if (SUCCEEDED(hr)) hr = dec->GetFrame(frameIndex, &frame);
    if (SUCCEEDED(hr)) hr = f->CreateFormatConverter(&conv);
    if (SUCCEEDED(hr))
        hr = conv->Initialize(frame.Get(), premultiplied ? GUID_WICPixelFormat32bppPBGRA : GUID_WICPixelFormat32bppBGRA,
                              WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom);
    UINT cw = 0, ch = 0;
    if (SUCCEEDED(hr)) hr = conv->GetSize(&cw, &ch);
    if (FAILED(hr)) {
        error = HrText(step, hr);
        return false;
    }
    const uint64_t total = (uint64_t)cw * ch * 4;
    if (cw == 0 || ch == 0 || total > 0xFFFFFFFFu) {
        error = Tr(L"The image is too large", L"Das Bild ist zu groß");
        return false;
    }
    try {
        pixels.resize((size_t)total);
    } catch (const std::bad_alloc&) {
        error = Tr(L"Not enough memory", L"Nicht genug Speicher");
        return false;
    }
    hr = conv->CopyPixels(nullptr, cw * 4, (UINT)total, pixels.data());
    if (FAILED(hr)) {
        pixels.clear();
        error = HrText(step, hr);
        return false;
    }
    w = (int)cw;
    h = (int)ch;
    return true;
}

bool WriteFileReplacing(const std::wstring& path, const std::vector<uint8_t>& bytes, std::wstring& error)
{
    const auto fail = [&](DWORD err) {
        wchar_t code[16];
        swprintf_s(code, L"%lu", err);
        if (err == ERROR_ACCESS_DENIED || err == ERROR_WRITE_PROTECT)
            error = Tr(L"No write access (folder protected, or the file is read-only or in use)",
                       L"Kein Schreibzugriff (Ordner geschützt oder Datei schreibgeschützt bzw. in Benutzung)");
        else if (err == ERROR_DISK_FULL || err == ERROR_HANDLE_DISK_FULL)
            error = Tr(L"Not enough space on the drive", L"Nicht genug Platz auf dem Laufwerk");
        else if (err == ERROR_SHARING_VIOLATION || err == ERROR_LOCK_VIOLATION)
            error = Tr(L"The file is in use by another program", L"Die Datei wird von einem anderen Programm benutzt");
        else
            error = Fmt(Tr(L"The file cannot be written (error %1)", L"Die Datei lässt sich nicht schreiben (Fehler %1)"),
                        { code });
        return false;
    };
    const std::wstring tmp = path + L".webptc.tmp";
    HANDLE h = CreateFileW(tmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return fail(GetLastError());
    size_t done = 0;
    DWORD err = 0;
    while (done < bytes.size()) {
        const DWORD chunk = (DWORD)std::min<size_t>(bytes.size() - done, 16u << 20);
        DWORD written = 0;
        if (!WriteFile(h, bytes.data() + done, chunk, &written, nullptr) || written != chunk) {
            err = GetLastError();
            if (!err) err = ERROR_WRITE_FAULT;
            break;
        }
        done += written;
    }
    if (!CloseHandle(h) && !err) err = GetLastError();
    if (!err && !MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
        err = GetLastError();
    if (err) {
        DeleteFileW(tmp.c_str());
        return fail(err);
    }
    return true;
}

std::wstring FormatBytes(uint64_t bytes)
{
    if (bytes < 1024)
        return std::to_wstring(bytes) + (bytes == 1 ? L" Byte" : Tr(L" bytes", L" Bytes"));
    static const wchar_t* units[] = { L"KB", L"MB", L"GB", L"TB" };
    double v = (double)bytes / 1024.0;
    int u = 0;
    while (v >= 1024.0 && u < 3) {
        v /= 1024.0;
        ++u;
    }
    // Drei gültige Stellen: 1,23 MB, 12,3 MB, 123 MB
    wchar_t buf[32];
    if (v < 9.995) swprintf_s(buf, L"%.2f", v);
    else if (v < 99.95) swprintf_s(buf, L"%.1f", v);
    else swprintf_s(buf, L"%.0f", v);
    std::wstring s = buf;
    if (Lang::IsGerman()) std::replace(s.begin(), s.end(), L'.', L',');
    return s + L" " + units[u];
}

std::wstring TargetFileName(const std::wstring& sourcePath, Format fmt)
{
    const size_t slash = sourcePath.find_last_of(L"\\/");
    std::wstring name = slash == std::wstring::npos ? sourcePath : sourcePath.substr(slash + 1);
    const size_t dot = name.find_last_of(L'.');
    if (dot != std::wstring::npos && dot > 0) name.resize(dot);
    if (name.empty()) name = Tr(L"image", L"bild");
    return name + L"." + Info(fmt).ext;
}

} // namespace Converter
