/**
 * WebpTC — Total Commander WLX plugin for viewing WebP images.
 *
 * Copyright (c) 2026 LordDog
 * Open source — feel free to use, modify, and distribute.
 * Credits are appreciated but not required.
 */
#include "Jpeg2000.h"
#include "Lang.h"
#include <windows.h>
#include <openjpeg.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <memory>
#include <new>

using Lang::Fmt;
using Lang::Tr;

namespace Jpeg2000 {

namespace {

// Meldungen von OpenJPEG (englisch); die letzte Fehlermeldung kommt in den
// Fehlertext, Warnungen und Infos werden verworfen.
struct Messages {
    std::wstring last;
};

void OnError(const char* msg, void* data)
{
    auto* m = static_cast<Messages*>(data);
    if (!m || !msg) return;
    std::wstring s;
    for (const char* p = msg; *p; ++p) s += (wchar_t)(unsigned char)*p;
    while (!s.empty() && (s.back() == L'\n' || s.back() == L'\r' || s.back() == L' ')) s.pop_back();
    m->last = s;
}

void Quiet(const char*, void*) {}

void SetHandlers(opj_codec_t* c, Messages* m)
{
    opj_set_error_handler(c, OnError, m);
    opj_set_warning_handler(c, Quiet, nullptr);
    opj_set_info_handler(c, Quiet, nullptr);
}

int Threads()
{
    if (!opj_has_thread_support()) return 0;
    const DWORD n = GetActiveProcessorCount(ALL_PROCESSOR_GROUPS);
    return (int)std::clamp<DWORD>(n, 1, 8);
}

// Ausgabe in einen std::vector. Der JP2-Encoder überspringt Platz für einen
// Kopf und schreibt ihn später per Seek nach.
struct MemOut {
    std::vector<uint8_t> data;
    size_t               pos = 0;
    bool                 failed = false;
};

OPJ_SIZE_T OutWrite(void* buf, OPJ_SIZE_T n, void* user)
{
    auto* s = static_cast<MemOut*>(user);
    try {
        if (s->pos + n > s->data.size()) s->data.resize(s->pos + n);
    } catch (const std::bad_alloc&) {
        s->failed = true;
        return (OPJ_SIZE_T)-1;
    }
    memcpy(s->data.data() + s->pos, buf, n);
    s->pos += n;
    return n;
}

OPJ_OFF_T OutSkip(OPJ_OFF_T n, void* user)
{
    auto* s = static_cast<MemOut*>(user);
    if (n < 0 && (OPJ_UINT64)(-n) > s->pos) return -1;
    s->pos = (size_t)((OPJ_OFF_T)s->pos + n);
    return n;
}

OPJ_BOOL OutSeek(OPJ_OFF_T n, void* user)
{
    if (n < 0) return OPJ_FALSE;
    static_cast<MemOut*>(user)->pos = (size_t)n;
    return OPJ_TRUE;
}

struct MemIn {
    const uint8_t* data;
    size_t         size;
    size_t         pos;
};

OPJ_SIZE_T InRead(void* buf, OPJ_SIZE_T n, void* user)
{
    auto* s = static_cast<MemIn*>(user);
    if (s->pos >= s->size) return (OPJ_SIZE_T)-1;
    n = std::min<OPJ_SIZE_T>(n, s->size - s->pos);
    memcpy(buf, s->data + s->pos, n);
    s->pos += n;
    return n;
}

OPJ_OFF_T InSkip(OPJ_OFF_T n, void* user)
{
    auto* s = static_cast<MemIn*>(user);
    if (n < 0) {
        const size_t back = std::min<size_t>((size_t)(-n), s->pos);
        s->pos -= back;
        return -(OPJ_OFF_T)back;
    }
    const size_t fwd = std::min<size_t>((size_t)n, s->size - s->pos);
    s->pos += fwd;
    return (OPJ_OFF_T)fwd;
}

OPJ_BOOL InSeek(OPJ_OFF_T n, void* user)
{
    auto* s = static_cast<MemIn*>(user);
    if (n < 0 || (OPJ_UINT64)n > s->size) return OPJ_FALSE;
    s->pos = (size_t)n;
    return OPJ_TRUE;
}

using ImagePtr = std::unique_ptr<opj_image_t, decltype(&opj_image_destroy)>;
using CodecPtr = std::unique_ptr<opj_codec_t, decltype(&opj_destroy_codec)>;
using StreamPtr = std::unique_ptr<opj_stream_t, decltype(&opj_stream_destroy)>;

std::wstring Failed(const wchar_t* step, const Messages& m)
{
    if (m.last.empty()) return Fmt(Tr(L"%1 failed", L"%1 fehlgeschlagen"), { step });
    return Fmt(Tr(L"%1 failed (%2)", L"%1 fehlgeschlagen (%2)"), { step, m.last });
}

const wchar_t* NoMemory() { return Tr(L"Not enough memory", L"Nicht genug Speicher"); }

} // namespace

double PsnrForQuality(int quality)
{
    // Linear von 26 dB (deutlich sichtbar) bis 52 dB (vom Original kaum zu
    // unterscheiden); 100 ist verlustfrei.
    const int q = std::clamp(quality, 1, 99);
    return 26.0 + (q - 1) * (52.0 - 26.0) / 98.0;
}

Options ForQuality(int quality)
{
    Options o;
    if (quality >= 100) return o;
    o.lossless = false;
    o.psnr = (float)PsnrForQuality(quality);
    return o;
}

bool Encode(const uint8_t* px, int w, int h, size_t stride, bool alpha, const Options& opt,
            std::vector<uint8_t>& out, std::wstring& error)
{
    out.clear();
    if (!px || w <= 0 || h <= 0) {
        error = Tr(L"No image", L"Kein Bild");
        return false;
    }
    const OPJ_UINT32 n = alpha ? 4 : 3;
    opj_image_cmptparm_t cp[4];
    memset(cp, 0, sizeof(cp));
    for (OPJ_UINT32 c = 0; c < n; ++c) {
        cp[c].dx = cp[c].dy = 1;
        cp[c].w = (OPJ_UINT32)w;
        cp[c].h = (OPJ_UINT32)h;
        cp[c].prec = 8;
        cp[c].sgnd = 0;
    }
    // Pro Kanal ein int32 je Pixel: bei sehr großen Bildern viel Speicher.
    ImagePtr img(opj_image_create(n, cp, OPJ_CLRSPC_SRGB), opj_image_destroy);
    if (!img) {
        error = NoMemory();
        return false;
    }
    img->x0 = img->y0 = 0;
    img->x1 = (OPJ_UINT32)w;
    img->y1 = (OPJ_UINT32)h;
    if (alpha) img->comps[3].alpha = 1;   // ergibt den cdef-Kasten: Kanal 4 = Deckkraft
    OPJ_INT32* r = img->comps[0].data;
    OPJ_INT32* g = img->comps[1].data;
    OPJ_INT32* b = img->comps[2].data;
    OPJ_INT32* a = alpha ? img->comps[3].data : nullptr;
    for (int y = 0; y < h; ++y) {
        const uint8_t* p = px + stride * (size_t)y;
        const size_t row = (size_t)y * (size_t)w;
        for (int x = 0; x < w; ++x, p += 4) {
            const size_t i = row + (size_t)x;
            b[i] = p[0];
            g[i] = p[1];
            r[i] = p[2];
            if (a) a[i] = p[3];
        }
    }

    opj_cparameters_t prm;
    opj_set_default_encoder_parameters(&prm);
    prm.tcp_numlayers = 1;
    prm.tcp_mct = 1;   // RGB → YCC, wie bei JPG (nur die drei Farbkanäle)
    if (opt.lossless || opt.psnr <= 0.0f) {
        prm.irreversible = 0;
        prm.tcp_rates[0] = 0.0f;
        prm.cp_disto_alloc = 1;
    } else {
        prm.irreversible = 1;
        prm.tcp_distoratio[0] = opt.psnr;
        prm.cp_fixed_quality = 1;
    }
    // Jede Auflösungsstufe halbiert das Bild; kleine Bilder vertragen weniger.
    int res = 6;
    while (res > 1 && (1 << (res - 1)) > std::min(w, h)) --res;
    prm.numresolution = res;

    Messages msgs;
    CodecPtr codec(opj_create_compress(OPJ_CODEC_JP2), opj_destroy_codec);
    if (!codec) {
        error = NoMemory();
        return false;
    }
    SetHandlers(codec.get(), &msgs);
    const wchar_t* step = Tr(L"JPEG 2000 encoding", L"JPEG-2000-Kodierung");
    if (!opj_setup_encoder(codec.get(), &prm, img.get())) {
        error = Failed(step, msgs);
        return false;
    }
    if (const int t = Threads()) opj_codec_set_threads(codec.get(), t);

    MemOut mo;
    try {
        mo.data.reserve(std::min<size_t>((size_t)w * h * n / 4 + 4096, (size_t)64 << 20));
    } catch (const std::bad_alloc&) {
        error = NoMemory();
        return false;
    }
    StreamPtr stream(opj_stream_create((OPJ_SIZE_T)1 << 20, OPJ_FALSE), opj_stream_destroy);
    if (!stream) {
        error = NoMemory();
        return false;
    }
    opj_stream_set_user_data(stream.get(), &mo, nullptr);
    opj_stream_set_write_function(stream.get(), OutWrite);
    opj_stream_set_skip_function(stream.get(), OutSkip);
    opj_stream_set_seek_function(stream.get(), OutSeek);

    const bool ok = opj_start_compress(codec.get(), img.get(), stream.get()) &&
                    opj_encode(codec.get(), stream.get()) && opj_end_compress(codec.get(), stream.get());
    if (!ok || mo.failed || mo.data.empty()) {
        error = mo.failed ? std::wstring(NoMemory()) : Failed(step, msgs);
        return false;
    }
    out.swap(mo.data);
    return true;
}

bool Decode(const uint8_t* data, size_t size, bool premultiplied, std::vector<uint8_t>& pixels, int& w, int& h,
            std::wstring& error)
{
    pixels.clear();
    w = h = 0;
    if (!data || size < 12) {
        error = Tr(L"No image data", L"Keine Bilddaten");
        return false;
    }
    const wchar_t* step = Tr(L"JPEG 2000 decoding", L"JPEG-2000-Dekodierung");
    Messages msgs;
    MemIn in{ data, size, 0 };
    // Reiner Codestream ohne JP2-Hülle (.j2k, .j2c) beginnt mit SOC + SIZ
    const bool codestream = data[0] == 0xFF && data[1] == 0x4F && data[2] == 0xFF && data[3] == 0x51;
    StreamPtr stream(opj_stream_create((OPJ_SIZE_T)1 << 20, OPJ_TRUE), opj_stream_destroy);
    CodecPtr codec(opj_create_decompress(codestream ? OPJ_CODEC_J2K : OPJ_CODEC_JP2), opj_destroy_codec);
    if (!stream || !codec) {
        error = NoMemory();
        return false;
    }
    opj_stream_set_user_data(stream.get(), &in, nullptr);
    opj_stream_set_user_data_length(stream.get(), (OPJ_UINT64)size);
    opj_stream_set_read_function(stream.get(), InRead);
    opj_stream_set_skip_function(stream.get(), InSkip);
    opj_stream_set_seek_function(stream.get(), InSeek);
    SetHandlers(codec.get(), &msgs);

    opj_dparameters_t prm;
    opj_set_default_decoder_parameters(&prm);
    if (!opj_setup_decoder(codec.get(), &prm)) {
        error = Failed(step, msgs);
        return false;
    }
    if (const int t = Threads()) opj_codec_set_threads(codec.get(), t);
    opj_image_t* raw = nullptr;
    if (!opj_read_header(stream.get(), codec.get(), &raw) || !raw) {
        if (raw) opj_image_destroy(raw);
        error = Failed(step, msgs);
        return false;
    }
    ImagePtr img(raw, opj_image_destroy);
    if (!opj_decode(codec.get(), stream.get(), img.get()) || !opj_end_decompress(codec.get(), stream.get())) {
        error = Failed(step, msgs);
        return false;
    }

    // Kanäle: Grau, Grau + Alpha, RGB oder RGBA (weitere bleiben unbeachtet).
    // Alpha ist der als Alpha markierte Kanal, sonst der zweite bzw. vierte.
    const OPJ_UINT32 n = img->numcomps;
    int alphaIndex = -1;
    for (OPJ_UINT32 c = 0; c < n; ++c)
        if (img->comps[c].alpha && alphaIndex < 0) alphaIndex = (int)c;
    if (alphaIndex < 0 && (n == 2 || n == 4)) alphaIndex = (int)n - 1;
    const OPJ_UINT32 colorCount = n - (alphaIndex >= 0 ? 1u : 0u);
    const bool gray = colorCount < 3;
    if (n == 0 || (alphaIndex >= 0 && alphaIndex < (gray ? 1 : 3)) || img->color_space == OPJ_CLRSPC_CMYK) {
        error = Tr(L"Unsupported JPEG 2000 image", L"Nicht unterstütztes JPEG-2000-Bild");
        return false;
    }
    const OPJ_UINT32 used[4] = { 0, gray ? 0u : 1u, gray ? 0u : 2u, alphaIndex >= 0 ? (OPJ_UINT32)alphaIndex : 0u };
    const OPJ_UINT32 cw = img->x1 - img->x0, ch = img->y1 - img->y0;
    // Alle Kanäle in voller Größe? Sonst unterabgetastet (z. B. YCbCr 4:2:0):
    // Werte werden für jedes Pixel aus dem passenden Kanalpixel genommen.
    bool full = true;
    for (OPJ_UINT32 c : used) {
        const opj_image_comp_t& k = img->comps[c];
        if (!k.data || k.dx < 1 || k.dy < 1 || k.w < 1 || k.h < 1 || k.prec < 1 || k.prec > 16) {
            error = Tr(L"Unsupported JPEG 2000 image", L"Nicht unterstütztes JPEG-2000-Bild");
            return false;
        }
        if (k.dx != 1 || k.dy != 1 || k.w != cw || k.h != ch) full = false;
    }
    // YCbCr statt RGB (laut Datei, oder wie bei opj_decompress angenommen,
    // wenn nur die Farbkanäle unterabgetastet sind)
    const bool ycc = !gray && (img->color_space == OPJ_CLRSPC_SYCC || img->color_space == OPJ_CLRSPC_EYCC ||
                               (img->color_space != OPJ_CLRSPC_SRGB && img->comps[0].dx == 1 &&
                                img->comps[0].dy == 1 && (img->comps[1].dx > 1 || img->comps[1].dy > 1)));
    const uint64_t bytes = (uint64_t)cw * ch * 4;
    if (cw == 0 || ch == 0 || cw > 0x7FFFFFFF || ch > 0x7FFFFFFF || bytes > (uint64_t)(SIZE_MAX / 2)) {
        error = Tr(L"The image is too large", L"Das Bild ist zu groß");
        return false;
    }
    try {
        pixels.resize((size_t)bytes);
    } catch (const std::bad_alloc&) {
        error = NoMemory();
        return false;
    }
    const auto scale = [&](OPJ_UINT32 c, int v) -> unsigned {
        const opj_image_comp_t& k = img->comps[c];
        if (k.sgnd) v += 1 << (k.prec - 1);
        if (k.prec > 8) v >>= (k.prec - 8);
        else if (k.prec < 8) v = v * 255 / ((1 << k.prec) - 1);
        return (unsigned)std::clamp(v, 0, 255);
    };
    // Kanalpixel zu Bildpixel (x, y)
    const auto at = [&](OPJ_UINT32 c, OPJ_UINT32 x, OPJ_UINT32 y) -> unsigned {
        const opj_image_comp_t& k = img->comps[c];
        if (full) return scale(c, k.data[(size_t)y * cw + x]);
        const int64_t cx = std::clamp<int64_t>((int64_t)(img->x0 + x) / k.dx - k.x0, 0, (int64_t)k.w - 1);
        const int64_t cy = std::clamp<int64_t>((int64_t)(img->y0 + y) / k.dy - k.y0, 0, (int64_t)k.h - 1);
        return scale(c, k.data[(size_t)cy * k.w + (size_t)cx]);
    };
    uint8_t* d = pixels.data();
    for (OPJ_UINT32 y = 0; y < ch; ++y) {
        for (OPJ_UINT32 x = 0; x < cw; ++x, d += 4) {
            unsigned r = at(used[0], x, y);
            unsigned g = gray ? r : at(used[1], x, y);
            unsigned b = gray ? r : at(used[2], x, y);
            if (ycc) {
                const double Y = r, cb = (double)g - 128.0, cr = (double)b - 128.0;
                r = (unsigned)std::clamp((int)std::lround(Y + 1.402 * cr), 0, 255);
                g = (unsigned)std::clamp((int)std::lround(Y - 0.344136 * cb - 0.714136 * cr), 0, 255);
                b = (unsigned)std::clamp((int)std::lround(Y + 1.772 * cb), 0, 255);
            }
            const unsigned a = alphaIndex >= 0 ? at(used[3], x, y) : 255u;
            if (premultiplied && a != 255) {
                d[0] = (uint8_t)((b * a + 127) / 255);
                d[1] = (uint8_t)((g * a + 127) / 255);
                d[2] = (uint8_t)((r * a + 127) / 255);
            } else {
                d[0] = (uint8_t)b;
                d[1] = (uint8_t)g;
                d[2] = (uint8_t)r;
            }
            d[3] = (uint8_t)a;
        }
    }
    w = (int)cw;
    h = (int)ch;
    return true;
}

} // namespace Jpeg2000
