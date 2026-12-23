/**
 * WebpTC — Tests für Dekoder (ImageFile: WebP, PNG, JPG, GIF, JPEG 2000, GameCube-Banner),
 * Pixelarbeit (EXIF-Drehung, Verkleinern, GIF-Leinwand), Zoom-Mathematik
 * (Viewport) und Umwandeln nach PNG, JPG, JPEG 2000 und GIF (Converter).
 * Die Testdaten erzeugt der Test selbst (libwebp-Encoder und eigene Kodierer).
 */
#include "Converter.h"
#include "FolderNav.h"
#include "Jpeg2000.h"
#include "Lang.h"
#include "Viewport.h"
#include "ImageFile.h"
#include "PixelOps.h"
#include <windows.h>
#include <webp/encode.h>
#include <webp/mux.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

namespace {

int g_failed = 0, g_checks = 0;

#define CHECK(cond)                                                                   \
    do {                                                                              \
        ++g_checks;                                                                   \
        if (!(cond)) {                                                                \
            ++g_failed;                                                               \
            std::printf("FEHLER %s:%d: %s\n", __FILE__, __LINE__, #cond);             \
        }                                                                             \
    } while (0)

bool Near(double a, double b, double eps = 1e-6) { return std::fabs(a - b) <= eps; }

// ── Testbilder ───────────────────────────────────────────────────────────────

std::vector<uint8_t> EncodeLossless(const std::vector<uint8_t>& bgra, int w, int h)
{
    uint8_t* out = nullptr;
    const size_t n = WebPEncodeLosslessBGRA(bgra.data(), w, h, w * 4, &out);
    std::vector<uint8_t> v(out, out + n);
    WebPFree(out);
    return v;
}

std::vector<uint8_t> EncodeLossy(const std::vector<uint8_t>& bgr, int w, int h)
{
    uint8_t* out = nullptr;
    const size_t n = WebPEncodeBGR(bgr.data(), w, h, w * 3, 90.0f, &out);
    std::vector<uint8_t> v(out, out + n);
    WebPFree(out);
    return v;
}

// Animation mit Frames in den Farben colors (ARGB), Dauern in ms
std::vector<uint8_t> EncodeAnimation(int w, int h, const std::vector<uint32_t>& colors,
                                     const std::vector<int>& durations, int loops)
{
    WebPAnimEncoderOptions opt;
    WebPAnimEncoderOptionsInit(&opt);
    opt.anim_params.loop_count = loops;
    opt.allow_mixed = 0;
    WebPAnimEncoder* enc = WebPAnimEncoderNew(w, h, &opt);
    WebPConfig cfg;
    WebPConfigInit(&cfg);
    cfg.lossless = 1;
    int ts = 0;
    for (size_t i = 0; i < colors.size(); ++i) {
        WebPPicture pic;
        WebPPictureInit(&pic);
        pic.use_argb = 1;
        pic.width = w;
        pic.height = h;
        WebPPictureAlloc(&pic);
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) pic.argb[y * pic.argb_stride + x] = colors[i];
        WebPAnimEncoderAdd(enc, &pic, ts, &cfg);
        WebPPictureFree(&pic);
        ts += durations[i];
    }
    WebPAnimEncoderAdd(enc, nullptr, ts, nullptr);
    WebPData data;
    WebPDataInit(&data);
    WebPAnimEncoderAssemble(enc, &data);
    std::vector<uint8_t> v(data.bytes, data.bytes + data.size);
    WebPDataClear(&data);
    WebPAnimEncoderDelete(enc);
    return v;
}

std::unique_ptr<ImageFile> Load(std::vector<uint8_t> data, ImageFile::Status& st)
{
    std::wstring err;
    return ImageFile::LoadMemory(std::move(data), st, err);
}

// ── Dekoder ──────────────────────────────────────────────────────────────────

void TestLosslessAlpha()
{
    const int w = 7, h = 5;
    std::vector<uint8_t> bgra((size_t)w * h * 4);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            uint8_t* p = &bgra[((size_t)y * w + x) * 4];
            p[0] = 200; p[1] = 100; p[2] = 50;          // B G R
            p[3] = (uint8_t)(x == 0 ? 0 : x == 1 ? 128 : 255);
        }
    ImageFile::Status st;
    auto img = Load(EncodeLossless(bgra, w, h), st);
    CHECK(st == ImageFile::Status::Ok);
    CHECK(img != nullptr);
    if (!img) return;
    CHECK(img->Width() == w && img->Height() == h);
    CHECK(img->HasAlpha());
    CHECK(!img->IsAnimated());
    CHECK(!img->Advance());
    const uint8_t* px = img->Pixels();
    // x=0: ganz durchsichtig -> vormultipliziert 0
    CHECK(px[0] == 0 && px[1] == 0 && px[2] == 0 && px[3] == 0);
    // x=1: Alpha 128 -> Farbe etwa halbiert
    const uint8_t* p1 = px + 4;
    CHECK(p1[3] == 128);
    CHECK(std::abs(p1[0] - 100) <= 1 && std::abs(p1[1] - 50) <= 1 && std::abs(p1[2] - 25) <= 1);
    // x=2: deckend -> unverändert (verlustfrei)
    const uint8_t* p2 = px + 8;
    CHECK(p2[0] == 200 && p2[1] == 100 && p2[2] == 50 && p2[3] == 255);
}

void TestLossyOpaque()
{
    const int w = 64, h = 40;
    std::vector<uint8_t> bgr((size_t)w * h * 3);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            uint8_t* p = &bgr[((size_t)y * w + x) * 3];
            p[0] = (uint8_t)(x * 4); p[1] = (uint8_t)(y * 6); p[2] = 128;
        }
    ImageFile::Status st;
    auto img = Load(EncodeLossy(bgr, w, h), st);
    CHECK(st == ImageFile::Status::Ok && img);
    if (!img) return;
    CHECK(img->Width() == w && img->Height() == h);
    CHECK(!img->HasAlpha());
    bool opaque = true;
    for (size_t i = 3; i < (size_t)w * h * 4; i += 4) opaque &= img->Pixels()[i] == 255;
    CHECK(opaque);
    // Verlustbehaftet, aber nah dran (Pixel in der Mitte)
    const uint8_t* c = img->Pixels() + ((size_t)20 * w + 32) * 4;
    CHECK(std::abs(c[0] - 128) <= 12 && std::abs(c[1] - 120) <= 12 && std::abs(c[2] - 128) <= 12);
}

void TestAnimation()
{
    // ARGB: rot, grün, blau; 100/200/300 ms; zwei Durchläufe
    auto data = EncodeAnimation(16, 12, { 0xFFFF0000u, 0xFF00FF00u, 0xFF0000FFu }, { 100, 200, 300 }, 2);
    ImageFile::Status st;
    auto img = Load(data, st);
    CHECK(st == ImageFile::Status::Ok && img);
    if (!img) return;
    CHECK(img->IsAnimated());
    CHECK(img->FrameCount() == 3);
    CHECK(img->LoopCount() == 2);
    CHECK(img->Width() == 16 && img->Height() == 12);
    // BGRA: rot = (0,0,255,255)
    auto color = [&]() { const uint8_t* p = img->Pixels(); return std::vector<int>{ p[0], p[1], p[2], p[3] }; };
    CHECK(img->FrameIndex() == 0 && img->FrameDurationMs() == 100);
    CHECK((color() == std::vector<int>{ 0, 0, 255, 255 }));
    CHECK(img->Advance());
    CHECK(img->FrameIndex() == 1 && img->FrameDurationMs() == 200);
    CHECK((color() == std::vector<int>{ 0, 255, 0, 255 }));
    CHECK(img->Advance());
    CHECK(img->FrameIndex() == 2 && img->FrameDurationMs() == 300);
    CHECK((color() == std::vector<int>{ 255, 0, 0, 255 }));
    // zweiter Durchlauf
    CHECK(img->Advance());
    CHECK(img->FrameIndex() == 0 && img->FrameDurationMs() == 100);
    CHECK((color() == std::vector<int>{ 0, 0, 255, 255 }));
    CHECK(img->Advance());
    CHECK(img->Advance());
    CHECK(img->FrameIndex() == 2);
    // Ende nach zwei Durchläufen
    CHECK(!img->Advance());

    // Endlos (loop 0) läuft weiter
    auto endless = Load(EncodeAnimation(8, 8, { 0xFFFF0000u, 0xFF00FF00u }, { 50, 50 }, 0), st);
    CHECK(endless && endless->LoopCount() == 0);
    if (endless) {
        bool all = true;
        for (int i = 0; i < 20; ++i) all &= endless->Advance();
        CHECK(all);
    }
}

void TestErrors()
{
    ImageFile::Status st;
    std::vector<uint8_t> junk = { 'B', 'M', 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 };   // BMP: nicht unser Format
    CHECK(!Load(junk, st) && st == ImageFile::Status::Unsupported);
    CHECK(!Load({}, st) && st == ImageFile::Status::Unsupported);
    // GIF-Kopf, aber keine Bilddaten: erkannt, aber Fehler mit Grund
    std::vector<uint8_t> gifJunk = { 'G', 'I', 'F', '8', '9', 'a', 0, 0, 0, 0, 0, 0, 0, 0 };
    std::wstring gifErr;
    CHECK(!ImageFile::LoadMemory(gifJunk, st, gifErr) && st == ImageFile::Status::Error && !gifErr.empty());

    // Gültiger Kopf, abgeschnittene Daten: WebP, aber Fehler
    std::vector<uint8_t> bgra(32 * 32 * 4, 0x80);
    auto data = EncodeLossless(bgra, 32, 32);
    data.resize(data.size() / 2);
    std::wstring err;
    auto img = ImageFile::LoadMemory(data, st, err);
    CHECK(!img && st == ImageFile::Status::Error);
    CHECK(!err.empty());

    std::wstring err2;
    auto missing = ImageFile::LoadFile(L"Z:\\gibt\\es\\nicht.webp", st, err2);
    CHECK(!missing && st == ImageFile::Status::Error && !err2.empty());
}

// ── Viewport ─────────────────────────────────────────────────────────────────

void TestFit()
{
    Viewport vp;
    vp.SetView(800, 600);
    vp.SetImage(4000, 1000);   // breit: Breite begrenzt
    CHECK(vp.IsFit());
    CHECK(Near(vp.Scale(), 0.2));
    CHECK(Near(vp.OffsetX(), 0.0));
    CHECK(Near(vp.OffsetY(), (600 - 200) / 2.0));
    CHECK(!vp.CanPan());

    vp.SetImage(1000, 3000);   // hoch: Höhe begrenzt
    CHECK(Near(vp.Scale(), 0.2));
    CHECK(Near(vp.OffsetX(), (800 - 200) / 2.0));
    CHECK(Near(vp.OffsetY(), 0.0));

    vp.SetImage(100, 50);      // klein: 100 %, mittig, nicht hochskaliert
    CHECK(Near(vp.Scale(), 1.0));
    CHECK(Near(vp.OffsetX(), 350.0) && Near(vp.OffsetY(), 275.0));

    // Fenstergröße 0 (minimiert) und danach wieder normal: eingepasst
    vp.SetImage(4000, 3000);
    vp.SetView(0, 0);
    vp.SetView(400, 300);
    CHECK(vp.IsFit() && Near(vp.Scale(), 0.1));
}

void TestResizeRefits()
{
    Viewport vp;
    vp.SetView(800, 600);
    vp.SetImage(1600, 1200);
    CHECK(Near(vp.Scale(), 0.5));
    vp.SetView(400, 300);      // eingepasst: folgt dem Fenster
    CHECK(vp.IsFit() && Near(vp.Scale(), 0.25));
    vp.SetView(2000, 2000);    // größer als das Bild: höchstens 100 %
    CHECK(Near(vp.Scale(), 1.0));
}

void TestZoomKeepsAnchor()
{
    Viewport vp;
    vp.SetView(800, 600);
    vp.SetImage(4000, 3000);   // Einpassen: 0.2
    const double ax = 300, ay = 200;
    const double ix = vp.ViewToImageX(ax), iy = vp.ViewToImageY(ay);
    vp.ZoomStep(+1, ax, ay);   // -> 0.25
    CHECK(!vp.IsFit());
    CHECK(Near(vp.Scale(), 0.25));
    CHECK(Near(vp.ViewToImageX(ax), ix) && Near(vp.ViewToImageY(ay), iy));
    vp.ZoomTo(2.0, ax, ay);
    CHECK(Near(vp.ViewToImageX(ax), ix, 1e-6) && Near(vp.ViewToImageY(ay), iy, 1e-6));
    CHECK(vp.CanPan());
}

void TestZoomSteps()
{
    Viewport vp;
    vp.SetView(800, 600);
    vp.SetImage(2000, 1500);   // Einpassen: 0.4
    CHECK(Near(vp.FitScale(), 0.4));
    CHECK(Near(vp.NextScale(0.4, +1), 0.5));
    CHECK(Near(vp.NextScale(0.4, -1), 1.0 / 3));
    // Die Einpass-Größe ist selbst eine Stufe
    CHECK(Near(vp.NextScale(0.5, -1), 0.4));
    CHECK(Near(vp.NextScale(1.0 / 3, +1), 0.4));
    // Zurück auf die Einpass-Stufe: wieder eingepasst und mittig
    vp.ZoomStepCentered(+3);
    CHECK(!vp.IsFit());
    vp.ZoomStepCentered(-3);
    CHECK(vp.IsFit() && Near(vp.Scale(), 0.4));
    // Grenzen
    CHECK(Near(vp.NextScale(Viewport::kMaxScale, +1), Viewport::kMaxScale));
    CHECK(Near(vp.NextScale(Viewport::kMinScale, -1), Viewport::kMinScale));
    vp.ZoomTo(1000.0, 0, 0);
    CHECK(Near(vp.Scale(), Viewport::kMaxScale));
    vp.ZoomTo(0.0001, 0, 0);
    CHECK(Near(vp.Scale(), Viewport::kMinScale));

    // Riesiges Bild in winzigem Fenster: Einpassen unter 1 % ist erlaubt
    vp.SetView(50, 50);
    vp.SetImage(16000, 16000);
    CHECK(Near(vp.Scale(), 50.0 / 16000));
    CHECK(Near(vp.NextScale(vp.Scale(), -1), vp.Scale()));
}

void TestPanClamp()
{
    Viewport vp;
    vp.SetView(800, 600);
    vp.SetImage(1600, 1200);
    vp.ZoomTo(1.0, 0, 0);      // Anker links oben: linke obere Bildecke sichtbar
    CHECK(Near(vp.OffsetX(), 0.0) && Near(vp.OffsetY(), 0.0));
    vp.PanBy(500, 500);        // nicht über den Rand hinaus
    CHECK(Near(vp.OffsetX(), 0.0) && Near(vp.OffsetY(), 0.0));
    vp.PanBy(-5000, -5000);    // rechte untere Ecke
    CHECK(Near(vp.OffsetX(), 800.0 - 1600) && Near(vp.OffsetY(), 600.0 - 1200));
    vp.PanBy(100, 50);
    CHECK(Near(vp.OffsetX(), -700.0) && Near(vp.OffsetY(), -550.0));

    // Nur in einer Richtung größer: dort verschiebbar, sonst mittig
    vp.SetImage(1600, 300);
    vp.ZoomTo(1.0, 400, 300);
    CHECK(vp.CanPan());
    CHECK(Near(vp.OffsetY(), 150.0));
    vp.PanBy(0, 100);
    CHECK(Near(vp.OffsetY(), 150.0));
}

void TestResizeKeepsCenter()
{
    Viewport vp;
    vp.SetView(800, 600);
    vp.SetImage(4000, 3000);
    vp.ZoomTo(1.0, 400, 300);
    const double cx = vp.ViewToImageX(400), cy = vp.ViewToImageY(300);
    vp.SetView(1000, 700);
    CHECK(!vp.IsFit());
    CHECK(Near(vp.ViewToImageX(500), cx) && Near(vp.ViewToImageY(350), cy));
}

// ── Umwandeln (PNG / JPG) ────────────────────────────────────────────────────

// Bild mit allen Alpha-Stufen: Farbe hängt von x/y ab, Alpha von x.
std::vector<uint8_t> AlphaPattern(int w, int h)
{
    std::vector<uint8_t> px((size_t)w * h * 4);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            uint8_t* p = &px[((size_t)y * w + x) * 4];
            p[0] = (uint8_t)(x * 7 + y);
            p[1] = (uint8_t)(y * 5);
            p[2] = (uint8_t)(255 - x * 3);
            p[3] = (uint8_t)((x * 255) / (w - 1));
        }
    return px;
}

void TestStraightDecode()
{
    const int w = 64, h = 16;
    const auto src = AlphaPattern(w, h);
    ImageFile::Status st;
    auto img = Load(EncodeLossless(src, w, h), st);
    CHECK(st == ImageFile::Status::Ok && img);
    if (!img) return;
    CHECK(!img->FileData().empty());   // bleibt für das Umwandeln erhalten
    std::vector<uint8_t> out;
    int ow = 0, oh = 0;
    std::wstring err;
    CHECK(ImageFile::DecodeStraight(img->FileData(), 0, out, ow, oh, err));
    CHECK(ow == w && oh == h && out.size() == src.size());
    // Verlustfrei: jede Farbe mit Alpha > 0 exakt (unter Alpha 0 darf der
    // WebP-Encoder die Farbe verwerfen).
    bool exact = out.size() == src.size();
    for (size_t i = 0; exact && i < src.size(); i += 4) {
        if (out[i + 3] != src[i + 3]) exact = false;
        else if (src[i + 3] && memcmp(&out[i], &src[i], 3) != 0) exact = false;
    }
    CHECK(exact);

    // Animation: zweiter Frame
    auto anim = Load(EncodeAnimation(8, 6, { 0xFF0000FF, 0x8000FF00, 0xFFFF0000 }, { 100, 100, 100 }, 0), st);
    CHECK(anim && anim->IsAnimated());
    if (!anim) return;
    CHECK(ImageFile::DecodeStraight(anim->FileData(), 1, out, ow, oh, err));
    CHECK(ow == 8 && oh == 6);
    CHECK(out.size() >= 4 && out[0] == 0 && out[1] == 255 && out[2] == 0 && out[3] == 128);
    CHECK(!ImageFile::DecodeStraight(anim->FileData(), 7, out, ow, oh, err));   // gibt es nicht
}

void TestPngRoundTrip()
{
    const int w = 64, h = 16;
    const auto src = AlphaPattern(w, h);
    CHECK(!Converter::IsOpaque(src.data(), w, h, (size_t)w * 4));
    std::vector<uint8_t> png, back;
    std::wstring err;
    CHECK(Converter::EncodePng(src.data(), w, h, (size_t)w * 4, false, png, err));
    CHECK(png.size() > 8 && memcmp(png.data(), "\x89PNG\r\n\x1a\n", 8) == 0);
    int bw = 0, bh = 0;
    CHECK(Converter::Decode(png, false, back, bw, bh, err));
    CHECK(bw == w && bh == h);
    CHECK(back == src);   // halbdurchsichtige Pixel exakt, auch die Farbe unter Alpha 0

    // Deckend: 24 Bit, Alpha wieder 255
    auto opaque = src;
    for (size_t i = 3; i < opaque.size(); i += 4) opaque[i] = 255;
    CHECK(Converter::IsOpaque(opaque.data(), w, h, (size_t)w * 4));
    std::vector<uint8_t> png24;
    CHECK(Converter::EncodePng(opaque.data(), w, h, (size_t)w * 4, true, png24, err));
    CHECK(png24.size() > 26 && png24[25] == 2);   // IHDR: Farbtyp 2 = RGB ohne Alpha
    CHECK(Converter::Decode(png24, false, back, bw, bh, err));
    CHECK(back == opaque);
}

void TestJpeg()
{
    // Auf Weiß setzen: vormultipliziert, also Weiß + c' − a
    const uint8_t premul[8] = { 0, 0, 128, 128,   // halb durchsichtiges Rot
                                0, 0, 0, 0 };     // ganz durchsichtig
    std::vector<uint8_t> bgr;
    size_t bgrStride = 0;
    Converter::FlattenOnWhite(premul, 2, 1, 8, bgr, bgrStride);
    CHECK(bgrStride == 8);
    CHECK(bgr[0] == 127 && bgr[1] == 127 && bgr[2] == 255);
    CHECK(bgr[3] == 255 && bgr[4] == 255 && bgr[5] == 255);

    // Fotoähnliches Bild: Verläufe plus Rauschen
    const int w = 96, h = 64;
    std::vector<uint8_t> px((size_t)w * h * 4);
    unsigned seed = 12345;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            seed = seed * 1103515245u + 12345u;
            const int n = (int)((seed >> 16) % 40) - 20;
            uint8_t* p = &px[((size_t)y * w + x) * 4];
            p[0] = (uint8_t)std::clamp(x * 2 + n, 0, 255);
            p[1] = (uint8_t)std::clamp(y * 3 + n, 0, 255);
            p[2] = (uint8_t)std::clamp(200 - x + n, 0, 255);
            p[3] = 255;
        }
    std::wstring err;
    std::vector<uint8_t> low, high, dl, dh;
    CHECK(Converter::EncodeJpeg(px.data(), w, h, (size_t)w * 4, 10, low, err));
    CHECK(Converter::EncodeJpeg(px.data(), w, h, (size_t)w * 4, 95, high, err));
    CHECK(low.size() > 2 && low[0] == 0xFF && low[1] == 0xD8);
    CHECK(low.size() < high.size());   // weniger Qualität, kleinere Datei
    int dw = 0, dhh = 0;
    CHECK(Converter::Decode(low, true, dl, dw, dhh, err) && dw == w && dhh == h);
    CHECK(Converter::Decode(high, true, dh, dw, dhh, err) && dw == w && dhh == h);
    const auto meanError = [&](const std::vector<uint8_t>& d) {
        if (d.size() != px.size()) return 1e9;
        double sum = 0;
        for (size_t i = 0; i < px.size(); i += 4)
            for (int c = 0; c < 3; ++c) sum += std::abs((int)d[i + c] - (int)px[i + c]);
        return sum / ((double)w * h * 3);
    };
    const double eLow = meanError(dl), eHigh = meanError(dh);
    CHECK(eHigh < eLow);
    CHECK(eHigh < 8.0);
    CHECK(dh.size() == px.size() && dh[3] == 255);

    // Ganz durchsichtiges Bild wird weiß
    std::vector<uint8_t> clear((size_t)16 * 16 * 4, 0), jpg, dc;
    CHECK(Converter::EncodeJpeg(clear.data(), 16, 16, 64, 90, jpg, err));
    CHECK(Converter::Decode(jpg, true, dc, dw, dhh, err));
    CHECK(dc.size() == clear.size() && dc[0] >= 250 && dc[1] >= 250 && dc[2] >= 250);

    // Ungültige Eingaben
    CHECK(!Converter::EncodeJpeg(nullptr, 0, 0, 0, 80, jpg, err) && !err.empty());
    CHECK(!Converter::Decode(std::vector<uint8_t>{ 1, 2, 3 }, true, dc, dw, dhh, err));
}

// Fotoähnliches Bild: Verläufe plus Rauschen, deckend
std::vector<uint8_t> NoisyPhoto(int w, int h)
{
    std::vector<uint8_t> px((size_t)w * h * 4);
    unsigned seed = 4711;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            seed = seed * 1103515245u + 12345u;
            const int n = (int)((seed >> 16) % 40) - 20;
            uint8_t* p = &px[((size_t)y * w + x) * 4];
            p[0] = (uint8_t)std::clamp(x * 2 + n, 0, 255);
            p[1] = (uint8_t)std::clamp(y * 3 + n, 0, 255);
            p[2] = (uint8_t)std::clamp(200 - x + n, 0, 255);
            p[3] = 255;
        }
    return px;
}

void TestJpeg2000()
{
    std::wstring err;
    // Verlustfrei mit Alpha: alle vier Kanäle exakt, auch die Farbe unter Alpha 0
    const int w = 64, h = 16;
    const auto src = AlphaPattern(w, h);
    std::vector<uint8_t> jp2, back;
    CHECK(Converter::EncodeJp2(src.data(), w, h, (size_t)w * 4, false, 100, jp2, err));
    static const uint8_t sig[12] = { 0, 0, 0, 12, 'j', 'P', ' ', ' ', 0x0D, 0x0A, 0x87, 0x0A };
    CHECK(jp2.size() > 12 && memcmp(jp2.data(), sig, 12) == 0);   // JP2-Datei, nicht nur Codestream
    int bw = 0, bh = 0;
    CHECK(Converter::DecodeJp2(jp2, false, back, bw, bh, err));
    CHECK(bw == w && bh == h);
    CHECK(back == src);

    // Vormultipliziert dekodiert (für die Vorschau)
    std::vector<uint8_t> pm;
    CHECK(Converter::DecodeJp2(jp2, true, pm, bw, bh, err) && pm.size() == src.size());
    bool premulOk = pm.size() == src.size();
    for (size_t i = 0; premulOk && i < src.size(); i += 4)
        for (int c = 0; c < 3; ++c)
            if (pm[i + c] != (uint8_t)((src[i + c] * src[i + 3] + 127) / 255)) premulOk = false;
    CHECK(premulOk);

    // Deckend: drei Kanäle, Alpha wieder 255
    auto opaque = src;
    for (size_t i = 3; i < opaque.size(); i += 4) opaque[i] = 255;
    std::vector<uint8_t> jp2o;
    CHECK(Converter::EncodeJp2(opaque.data(), w, h, (size_t)w * 4, true, 100, jp2o, err));
    CHECK(Converter::DecodeJp2(jp2o, false, back, bw, bh, err) && back == opaque);
    CHECK(jp2o.size() < jp2.size());

    // Kleine und ungerade Größen (weniger Auflösungsstufen)
    for (const auto& sz : { std::pair<int, int>{ 1, 1 }, { 3, 2 }, { 17, 5 }, { 40, 33 } }) {
        const auto p = AlphaPattern(std::max(sz.first, 2), sz.second);
        std::vector<uint8_t> one((size_t)sz.first * sz.second * 4);
        for (int y = 0; y < sz.second; ++y)
            memcpy(&one[(size_t)y * sz.first * 4], &p[(size_t)y * std::max(sz.first, 2) * 4], (size_t)sz.first * 4);
        std::vector<uint8_t> j, b;
        const bool ok = Converter::EncodeJp2(one.data(), sz.first, sz.second, (size_t)sz.first * 4, false, 100, j, err) &&
                        Converter::DecodeJp2(j, false, b, bw, bh, err);
        CHECK(ok && bw == sz.first && bh == sz.second && b == one);
    }

    // Verlustbehaftet: weniger Qualität, kleinere Datei und größere Abweichung
    const int pw = 96, ph = 64;
    const auto photo = NoisyPhoto(pw, ph);
    std::vector<uint8_t> low, high, dl, dh;
    CHECK(Converter::EncodeJp2(photo.data(), pw, ph, (size_t)pw * 4, true, 10, low, err));
    CHECK(Converter::EncodeJp2(photo.data(), pw, ph, (size_t)pw * 4, true, 90, high, err));
    CHECK(low.size() < high.size());
    CHECK(Converter::DecodeJp2(low, false, dl, bw, bh, err) && bw == pw && bh == ph);
    CHECK(Converter::DecodeJp2(high, false, dh, bw, bh, err) && bw == pw && bh == ph);
    const auto meanError = [&](const std::vector<uint8_t>& d) {
        if (d.size() != photo.size()) return 1e9;
        double sum = 0;
        for (size_t i = 0; i < photo.size(); i += 4)
            for (int c = 0; c < 3; ++c) sum += std::abs((int)d[i + c] - (int)photo[i + c]);
        return sum / ((double)pw * ph * 3);
    };
    CHECK(meanError(dh) < meanError(dl));
    CHECK(meanError(dh) < 4.0);

    // Qualitätsregler: Ziel steigt mit jeder Stufe, 100 = verlustfrei
    bool rising = true;
    for (int q = 1; q < 99; ++q)
        if (!(Jpeg2000::PsnrForQuality(q) < Jpeg2000::PsnrForQuality(q + 1))) rising = false;
    CHECK(rising);
    CHECK(Jpeg2000::ForQuality(100).lossless && !Jpeg2000::ForQuality(99).lossless);

    // Ungültige Eingaben
    CHECK(!Converter::EncodeJp2(nullptr, 0, 0, 0, true, 50, jp2, err) && !err.empty());
    err.clear();
    CHECK(!Converter::DecodeJp2(std::vector<uint8_t>(64, 7), true, back, bw, bh, err) && !err.empty());
    std::vector<uint8_t> cut(jp2.begin(), jp2.begin() + jp2.size() / 2);
    CHECK(!Converter::DecodeJp2(cut, true, back, bw, bh, err));
}

// Positionen der Graphic Control Extensions (21 F9 04 …) im GIF
std::vector<size_t> FindGce(const std::vector<uint8_t>& gif)
{
    std::vector<size_t> pos;
    for (size_t i = 0; i + 8 <= gif.size(); ++i)
        if (gif[i] == 0x21 && gif[i + 1] == 0xF9 && gif[i + 2] == 0x04 && gif[i + 7] == 0) pos.push_back(i);
    return pos;
}

// Wiederholungen aus dem NETSCAPE2.0-Block, -1 = kein Block
int NetscapeLoopsIn(const std::vector<uint8_t>& gif)
{
    static const char app[] = "NETSCAPE2.0";
    for (size_t i = 0; i + 11 + 5 <= gif.size(); ++i)
        if (memcmp(&gif[i], app, 11) == 0 && gif[i + 11] == 3 && gif[i + 12] == 1)
            return gif[i + 13] | (gif[i + 14] << 8);
    return -1;
}

void TestGif()
{
    std::wstring err;
    CHECK(Converter::GifWriter::DelayCs(0) == 0 && Converter::GifWriter::DelayCs(5) == 1 &&
          Converter::GifWriter::DelayCs(10) == 1);
    CHECK(Converter::GifWriter::DelayCs(11) == 2 && Converter::GifWriter::DelayCs(15) == 2 &&
          Converter::GifWriter::DelayCs(100) == 10 && Converter::GifWriter::DelayCs(1234) == 123);
    CHECK(Converter::GifWriter::NetscapeLoops(0) == 0 && Converter::GifWriter::NetscapeLoops(1) == -1 &&
          Converter::GifWriter::NetscapeLoops(2) == 1 && Converter::GifWriter::NetscapeLoops(70000) == 65535);

    // Standbild: Transparenz unter 50 % Alpha, deckendes Schwarz bleibt deckend
    const int w = 8, h = 4;
    const uint8_t colors[8][4] = { { 0, 0, 0, 0 },     { 0, 0, 0, 255 },   { 255, 255, 255, 255 }, { 0, 0, 255, 255 },
                                   { 0, 255, 0, 200 }, { 255, 0, 0, 100 }, { 10, 20, 30, 128 },    { 10, 20, 30, 127 } };
    std::vector<uint8_t> px((size_t)w * h * 4);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) memcpy(&px[((size_t)y * w + x) * 4], colors[x], 4);
    Converter::GifWriter gw;
    std::vector<uint8_t> gif, back;
    CHECK(gw.Begin(w, h, false, 0, err));
    CHECK(gw.AddFrame(px.data(), (size_t)w * 4, 0, err));
    CHECK(gw.Finish(gif, err));
    CHECK(gif.size() > 6 && memcmp(gif.data(), "GIF89a", 6) == 0);
    CHECK(NetscapeLoopsIn(gif) == -1);   // Standbild: keine Wiederholungen
    int bw = 0, bh = 0;
    unsigned frames = 0;
    CHECK(Converter::Decode(gif, false, back, bw, bh, err, 0, &frames));
    CHECK(bw == w && bh == h && frames == 1);
    bool ok = back.size() == px.size();
    for (int x = 0; ok && x < w; ++x) {
        const uint8_t* b = &back[(size_t)x * 4];
        if (colors[x][3] < 128) {
            if (b[3] != 0) ok = false;
        } else if (b[3] != 255 || memcmp(b, colors[x], 3) != 0) {
            ok = false;   // wenige Farben: exakt, nur Alpha wird 255
        }
    }
    CHECK(ok);

    // Animation aus einer WebP-Datei: Frames, Zeiten, Wiederholungen
    const auto anim = EncodeAnimation(8, 6, { 0xFF0000FF, 0x0000FF00, 0xFFFF0000 }, { 100, 200, 300 }, 3);
    int calls = 0;
    std::vector<int> durations;
    CHECK(ImageFile::ForEachStraightFrame(
        anim,
        [&](const ImageFile::StraightFrame& f) {
            ++calls;
            durations.push_back(f.durationMs);
            return f.count == 3 && f.loopCount == 3 && f.width == 8 && f.height == 6;
        },
        err));
    CHECK(calls == 3 && (durations == std::vector<int>{ 100, 200, 300 }));
    CHECK(Converter::EncodeGifFromFile(anim, nullptr, gif, err));
    CHECK(Converter::Decode(gif, false, back, bw, bh, err, 2, &frames));
    CHECK(frames == 3 && bw == 8 && bh == 6);
    CHECK(back.size() >= 4 && back[0] == 0 && back[1] == 0 && back[2] == 255 && back[3] == 255);   // Rot
    CHECK(Converter::Decode(gif, false, back, bw, bh, err, 1));
    CHECK(back.size() >= 4 && back[3] == 0);   // zweiter Frame ganz durchsichtig
    CHECK(!Converter::Decode(gif, false, back, bw, bh, err, 3));
    const auto gce = FindGce(gif);
    CHECK(gce.size() == 3);
    if (gce.size() == 3) {
        const auto delay = [&](size_t i) { return gif[gce[i] + 4] | (gif[gce[i] + 5] << 8); };
        CHECK(delay(0) == 10 && delay(1) == 20 && delay(2) == 30);
        CHECK(((gif[gce[0] + 3] >> 2) & 7) == 2);   // Entsorgung: Hintergrund
        CHECK((gif[gce[1] + 3] & 1) == 1);          // Transparenzflag im zweiten Frame
    }
    CHECK(NetscapeLoopsIn(gif) == 2);   // WebP: 3-mal abspielen = GIF: 2 Wiederholungen

    // Endlos bzw. einmal
    CHECK(Converter::EncodeGifFromFile(EncodeAnimation(4, 4, { 0xFF0000FF, 0xFF00FF00 }, { 50, 50 }, 0), nullptr,
                                       gif, err));
    CHECK(NetscapeLoopsIn(gif) == 0);
    CHECK(Converter::EncodeGifFromFile(EncodeAnimation(4, 4, { 0xFF0000FF, 0xFF00FF00 }, { 50, 50 }, 1), nullptr,
                                       gif, err));
    CHECK(NetscapeLoopsIn(gif) == -1);

    // Abbrechen
    int asked = 0;
    err = L"x";
    CHECK(!Converter::EncodeGifFromFile(anim, [&] { return ++asked == 2; }, gif, err));
    CHECK(err.empty() && gif.empty() && asked == 2);

    // Standbild aus WebP mit Alpha
    CHECK(Converter::EncodeGifFromFile(EncodeLossless(px, w, h), nullptr, gif, err));
    CHECK(Converter::Decode(gif, false, back, bw, bh, err, 0, &frames) && frames == 1 && bw == w);
    CHECK(back.size() == px.size() && back[3] == 0 && back[7] == 255);

    // Ungültig
    Converter::GifWriter bad;
    CHECK(!bad.Begin(0, 5, false, 0, err));
    CHECK(!bad.Finish(gif, err));
}

void TestFormats()
{
    using Converter::Format;
    for (Format f : { Format::Png, Format::Jpeg, Format::Jp2, Format::Gif }) CHECK(Converter::Info(f).fmt == f);
    Format f = Format::Png;
    CHECK(Converter::FormatFromKey(L"JP2", f) && f == Format::Jp2);
    CHECK(Converter::FormatFromKey(L"gif", f) && f == Format::Gif);
    CHECK(Converter::FormatFromKey(L"jpg", f) && f == Format::Jpeg);
    CHECK(!Converter::FormatFromKey(L"bmp", f) && f == Format::Jpeg);
    CHECK(!Converter::FormatFromKey(L"", f));
    CHECK(Converter::ExtensionFits(Format::Jpeg, L"JPEG") && Converter::ExtensionFits(Format::Jpeg, L"jpg"));
    CHECK(!Converter::ExtensionFits(Format::Jpeg, L"jp") && !Converter::ExtensionFits(Format::Jpeg, L"jpgx"));
    CHECK(Converter::ExtensionFits(Format::Jp2, L"jp2") && !Converter::ExtensionFits(Format::Jp2, L"j2k"));
    CHECK(Converter::ExtensionFits(Format::Gif, L"GIF") && !Converter::ExtensionFits(Format::Gif, L""));
    CHECK(Converter::TargetFileName(L"C:\\a\\bild.webp", Format::Jp2) == L"bild.jp2");
    CHECK(Converter::TargetFileName(L"C:\\a\\bild.webp", Format::Gif) == L"bild.gif");
    CHECK(Converter::Info(Format::Jp2).hasQuality && !Converter::Info(Format::Gif).hasQuality);
}

void TestWriteFile()
{
    wchar_t tmp[MAX_PATH + 1];
    GetTempPathW(MAX_PATH + 1, tmp);
    const std::wstring path = std::wstring(tmp) + L"webptest_write.bin";
    const auto readAll = [&]() {
        std::vector<uint8_t> v;
        FILE* f = nullptr;
        if (_wfopen_s(&f, path.c_str(), L"rb") || !f) return v;
        int c;
        while ((c = fgetc(f)) != EOF) v.push_back((uint8_t)c);
        fclose(f);
        return v;
    };
    std::wstring err;
    CHECK(Converter::WriteFileReplacing(path, { 1, 2, 3 }, err));
    CHECK((readAll() == std::vector<uint8_t>{ 1, 2, 3 }));
    CHECK(Converter::WriteFileReplacing(path, { 9, 8, 7, 6 }, err));   // ersetzt
    CHECK((readAll() == std::vector<uint8_t>{ 9, 8, 7, 6 }));
    CHECK(GetFileAttributesW((path + L".webptc.tmp").c_str()) == INVALID_FILE_ATTRIBUTES);
    DeleteFileW(path.c_str());
    CHECK(!Converter::WriteFileReplacing(std::wstring(tmp) + L"gibt_es_nicht_42\\x.png", { 1 }, err));
    CHECK(!err.empty());
}

void TestFolderNav()
{
    using namespace FolderNav;
    // Endungen
    CHECK(IsImageName(L"a.PNG") && IsImageName(L"foto.jpeg") && IsImageName(L"x.jp2") && IsImageName(L"y.Webp"));
    CHECK(IsImageName(L"opening.bnr") && IsImageName(L"OPENING.BNR"));
    CHECK(!IsImageName(L"a.txt") && !IsImageName(L"ohne_endung") && !IsImageName(L"bild.png.bak"));
    CHECK(!IsImageName(L"ordner.png\\datei"));
    // Reihenfolge wie im Explorer
    CHECK(Compare(L"bild2.png", L"bild10.png") < 0);
    CHECK(Compare(L"a.png", L"B.png") < 0 && Compare(L"B.png", L"a.png") > 0);
    CHECK(Compare(L"x.png", L"x.png") == 0);
    CHECK(SameName(L"Bild.PNG", L"bild.png") && !SameName(L"bild.png", L"bild.jpg"));

    // Nachbarn mit Ringsherum
    const std::vector<std::wstring> abc = { L"a.png", L"b.png", L"c.png" };
    bool wrapped = true;
    CHECK(Neighbor(abc, L"b.png", +1, wrapped) == 2 && !wrapped);
    CHECK(Neighbor(abc, L"B.PNG", -1, wrapped) == 0 && !wrapped);
    CHECK(Neighbor(abc, L"c.png", +1, wrapped) == 0 && wrapped);     // letztes → erstes
    CHECK(Neighbor(abc, L"a.png", -1, wrapped) == 2 && wrapped);     // erstes → letztes
    CHECK(Neighbor(abc, L"bb.png", +1, wrapped) == 2 && !wrapped);   // gelöscht: Stelle zählt
    CHECK(Neighbor(abc, L"bb.png", -1, wrapped) == 1 && !wrapped);
    CHECK(Neighbor(abc, L"z.png", +1, wrapped) == 0 && wrapped);
    CHECK(Neighbor(abc, L"0.png", -1, wrapped) == 2 && wrapped);
    CHECK(Neighbor({ L"a.png" }, L"a.png", +1, wrapped) == 0 && wrapped);   // nur ein Bild
    CHECK(Neighbor({}, L"a.png", +1, wrapped) == -1);

    // Ordner lesen: nur Bilder, sortiert, versteckte nur als gezeigte Datei
    wchar_t tmp[MAX_PATH + 1];
    GetTempPathW(MAX_PATH + 1, tmp);
    const std::wstring dir = std::wstring(tmp) + L"webptest_nav\\";
    CreateDirectoryW(dir.c_str(), nullptr);
    CreateDirectoryW((dir + L"unterordner.png").c_str(), nullptr);
    const wchar_t* files[] = { L"bild10.png", L"bild2.jpg", L"Z.webp", L"notiz.txt", L"versteckt.gif" };
    for (const wchar_t* f : files) {
        const HANDLE h = CreateFileW((dir + f).c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
        if (h != INVALID_HANDLE_VALUE) CloseHandle(h);
    }
    SetFileAttributesW((dir + L"versteckt.gif").c_str(), FILE_ATTRIBUTE_HIDDEN);
    CHECK((ListImages(dir, L"bild2.jpg") == std::vector<std::wstring>{ L"bild2.jpg", L"bild10.png", L"Z.webp" }));
    CHECK((ListImages(dir, L"versteckt.gif") ==
           std::vector<std::wstring>{ L"bild2.jpg", L"bild10.png", L"versteckt.gif", L"Z.webp" }));
    CHECK(ListImages(dir + L"gibt_es_nicht\\", L"").empty());
    SetFileAttributesW((dir + L"versteckt.gif").c_str(), FILE_ATTRIBUTE_NORMAL);
    for (const wchar_t* f : files) DeleteFileW((dir + f).c_str());
    RemoveDirectoryW((dir + L"unterordner.png").c_str());
    RemoveDirectoryW(dir.c_str());
}

void TestTexts()
{
    Lang::Set(Lang::Id::English);
    CHECK(Converter::FormatBytes(980) == L"980 bytes");
    CHECK(Converter::FormatBytes(12390) == L"12.1 KB");
    CHECK(Converter::FormatBytes(456 * 1024) == L"456 KB");
    CHECK(Converter::FormatBytes(1290000) == L"1.23 MB");
    Lang::Set(Lang::Id::German);
    CHECK(Converter::FormatBytes(1290000) == L"1,23 MB");
    CHECK(Converter::FormatBytes(500) == L"500 Bytes");
    Lang::Set(Lang::Id::English);
    CHECK(Converter::TargetFileName(L"C:\\a\\bild.webp", Converter::Format::Jpeg) == L"bild.jpg");
    CHECK(Converter::TargetFileName(L"C:\\a\\x.y.webp", Converter::Format::Png) == L"x.y.png");
    CHECK(Converter::TargetFileName(L"C:\\a.b\\ohne", Converter::Format::Png) == L"ohne.png");
}

// ── Weitere Formate im Betrachter ────────────────────────────────────────────

void TestSniff()
{
    const auto kind = [](std::vector<uint8_t> d) { return ImageFile::Sniff(d.data(), d.size()); };
    CHECK(kind({ 'R', 'I', 'F', 'F', 0, 0, 0, 0, 'W', 'E', 'B', 'P' }) == ImageKind::WebP);
    CHECK(kind({ 0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A }) == ImageKind::Png);
    CHECK(kind({ 0xFF, 0xD8, 0xFF, 0xE0 }) == ImageKind::Jpeg);
    CHECK(kind({ 'G', 'I', 'F', '8', '7', 'a' }) == ImageKind::Gif);
    CHECK(kind({ 'G', 'I', 'F', '8', '9', 'a' }) == ImageKind::Gif);
    CHECK(kind({ 0, 0, 0, 12, 'j', 'P', ' ', ' ', 0x0D, 0x0A, 0x87, 0x0A }) == ImageKind::Jp2);
    CHECK(kind({ 0xFF, 0x4F, 0xFF, 0x51 }) == ImageKind::Jp2);
    CHECK(kind({ 'B', 'N', 'R', '1' }) == ImageKind::Bnr && kind({ 'B', 'N', 'R', '2', 0 }) == ImageKind::Bnr);
    CHECK(kind({ 'B', 'N', 'R', '3' }) == ImageKind::None && kind({ 'B', 'N', 'R' }) == ImageKind::None);
    CHECK(kind({ 'R', 'I', 'F', 'F', 0, 0, 0, 0, 'W', 'A', 'V', 'E' }) == ImageKind::None);
    CHECK(kind({ 'G', 'I', 'F', '8', '8', 'a' }) == ImageKind::None);
    CHECK(kind({ 0xFF, 0xD8 }) == ImageKind::None);
    CHECK(kind({}) == ImageKind::None && ImageFile::Sniff(nullptr, 10) == ImageKind::None);
    CHECK(std::wstring(ImageFile::KindName(ImageKind::Jp2)) == L"JPEG 2000");
    CHECK(std::wstring(ImageFile::KindName(ImageKind::Jpeg)) == L"JPG");
    Lang::Set(Lang::Id::German);
    CHECK(std::wstring(ImageFile::KindName(ImageKind::Bnr)) == L"GameCube-Banner");
    Lang::Set(Lang::Id::English);
    CHECK(std::wstring(ImageFile::KindName(ImageKind::Bnr)) == L"GameCube banner");
}

// GameCube-Banner: Kopf, ab 0x20 das Bild (96 × 32, RGB5A3, Kacheln zu 4 × 4,
// je Pixel zwei Byte, höherwertiges zuerst), dahinter die Texte.
// raw: Pixelwerte in Dateireihenfolge (Rest 0 = ganz durchsichtig).
struct RawPixel {
    int      index;
    uint16_t value;
};

std::vector<uint8_t> MakeBanner(const char* magic, size_t size, const std::vector<RawPixel>& raw)
{
    std::vector<uint8_t> d(size, 0);
    memcpy(d.data(), magic, 4);
    for (const RawPixel& r : raw) {
        d[0x20 + (size_t)r.index * 2] = (uint8_t)(r.value >> 8);
        d[0x20 + (size_t)r.index * 2 + 1] = (uint8_t)r.value;
    }
    return d;
}

void TestBanner()
{
    std::wstring err;
    ImageFile::Status st;
    const auto at = [](const std::vector<uint8_t>& px, int x, int y) {
        const uint8_t* p = &px[((size_t)y * 96 + (size_t)x) * 4];
        return std::vector<uint8_t>{ p[0], p[1], p[2], p[3] };
    };
    // Dateireihenfolge: Kachel für Kachel, darin zeilenweise. Index 4 ist
    // x=0/y=1, Index 16 die zweite Kachel (x=4/y=0), Index 384 die erste
    // Kachel der zweiten Kachelreihe (x=0/y=4), 3071 das letzte Pixel.
    const std::vector<RawPixel> raw = {
        { 0, 0xFC00 },      // deckend rot
        { 1, 0x83E0 },      // deckend grün
        { 2, 0x8421 },      // deckend, je Kanal 1 von 31 → 8
        { 4, 0x801F },      // deckend blau
        { 16, 0x3F81 },     // Alpha 3 von 7 → 109, R 15 → 255, G 8 → 136, B 1 → 17
        { 384, 0xFFFF },    // deckend weiß
        { 3071, 0x7ABC },   // Alpha 7 → 255 ohne Bit 15: R 10 → 170, G 11 → 187, B 12 → 204
    };
    const auto bnr = MakeBanner("BNR1", 0x1960, raw);
    auto img = ImageFile::LoadMemory(bnr, st, err);
    CHECK(st == ImageFile::Status::Ok && img && img->Kind() == ImageKind::Bnr);
    if (img) {
        CHECK(img->Width() == 96 && img->Height() == 32 && img->HasAlpha() && !img->IsAnimated());
        const std::vector<uint8_t> shown(img->Pixels(), img->Pixels() + 96 * 32 * 4);
        CHECK((at(shown, 0, 0) == std::vector<uint8_t>{ 0, 0, 255, 255 }));
        CHECK((at(shown, 4, 0) == std::vector<uint8_t>{ 7, 58, 109, 109 }));   // vormultipliziert
        CHECK((at(shown, 5, 0) == std::vector<uint8_t>{ 0, 0, 0, 0 }));
    }
    std::vector<uint8_t> px;
    int w = 0, h = 0;
    CHECK(ImageFile::DecodeStraight(bnr, 0, px, w, h, err) && w == 96 && h == 32 && px.size() == 96u * 32 * 4);
    if (px.size() == 96u * 32 * 4) {
        CHECK((at(px, 0, 0) == std::vector<uint8_t>{ 0, 0, 255, 255 }));
        CHECK((at(px, 1, 0) == std::vector<uint8_t>{ 0, 255, 0, 255 }));
        CHECK((at(px, 2, 0) == std::vector<uint8_t>{ 8, 8, 8, 255 }));
        CHECK((at(px, 0, 1) == std::vector<uint8_t>{ 255, 0, 0, 255 }));
        CHECK((at(px, 4, 0) == std::vector<uint8_t>{ 17, 136, 255, 109 }));
        CHECK((at(px, 0, 4) == std::vector<uint8_t>{ 255, 255, 255, 255 }));
        CHECK((at(px, 95, 31) == std::vector<uint8_t>{ 204, 187, 170, 255 }));
        CHECK((at(px, 3, 0) == std::vector<uint8_t>{ 0, 0, 0, 0 }));
    }
    CHECK(!ImageFile::DecodeStraight(bnr, 1, px, w, h, err) && !err.empty());

    // Umwandeln: ein Standbild, auch als GIF
    int frames = 0;
    CHECK(ImageFile::ForEachStraightFrame(
        bnr,
        [&](const ImageFile::StraightFrame& f) {
            ++frames;
            return f.width == 96 && f.height == 32 && f.count == 1;
        },
        err));
    CHECK(frames == 1);
    std::vector<uint8_t> gif;
    CHECK(Converter::EncodeGifFromFile(bnr, nullptr, gif, err) && !gif.empty());

    // BNR2 (Europa, sechs Sprachen): gleiches Bild
    img = ImageFile::LoadMemory(MakeBanner("BNR2", 0x1FA0, raw), st, err);
    CHECK(img && img->Kind() == ImageKind::Bnr && img->Width() == 96);
    // Ganz deckend: kein Alpha
    std::vector<RawPixel> full;
    for (int i = 0; i < 96 * 32; ++i) full.push_back({ i, (uint16_t)(0x8000 | i) });
    img = ImageFile::LoadMemory(MakeBanner("BNR1", 0x1960, full), st, err);
    CHECK(img && !img->HasAlpha());
    // Ohne Texte reicht das Bild; fehlt ein Byte vom Bild: Fehler mit Grund
    img = ImageFile::LoadMemory(MakeBanner("BNR1", 0x20 + 96 * 32 * 2, raw), st, err);
    CHECK(img && st == ImageFile::Status::Ok);
    err.clear();
    img = ImageFile::LoadMemory(MakeBanner("BNR1", 0x20 + 96 * 32 * 2 - 1, raw), st, err);
    CHECK(!img && st == ImageFile::Status::Error && !err.empty());
    err.clear();
    img = ImageFile::LoadMemory({ 'B', 'N', 'R', '1' }, st, err);
    CHECK(!img && st == ImageFile::Status::Error && !err.empty());
}

// JPG mit EXIF-Ausrichtung: APP1 direkt nach SOI einfügen
std::vector<uint8_t> WithExifOrientation(const std::vector<uint8_t>& jpg, int orientation, bool bigEndian)
{
    std::vector<uint8_t> tiff;
    if (bigEndian)
        tiff = { 'M', 'M', 0, 42, 0, 0, 0, 8, 0, 1, 0x01, 0x12, 0, 3, 0, 0, 0, 1, 0, (uint8_t)orientation, 0, 0, 0, 0, 0, 0 };
    else
        tiff = { 'I', 'I', 42, 0, 8, 0, 0, 0, 1, 0, 0x12, 0x01, 3, 0, 1, 0, 0, 0, (uint8_t)orientation, 0, 0, 0, 0, 0, 0, 0 };
    std::vector<uint8_t> app1 = { 0xFF, 0xE1, 0, 0, 'E', 'x', 'i', 'f', 0, 0 };
    app1.insert(app1.end(), tiff.begin(), tiff.end());
    const size_t len = app1.size() - 2;
    app1[2] = (uint8_t)(len >> 8);
    app1[3] = (uint8_t)len;
    std::vector<uint8_t> out(jpg.begin(), jpg.begin() + 2);
    out.insert(out.end(), app1.begin(), app1.end());
    out.insert(out.end(), jpg.begin() + 2, jpg.end());
    return out;
}

void TestOrientation()
{
    // Ausrichtung lesen
    std::vector<uint8_t> bare = { 0xFF, 0xD8, 0xFF, 0xD9 };
    CHECK(Pixels::JpegExifOrientation(bare.data(), bare.size()) == 1);
    for (int o = 1; o <= 8; ++o) {
        const auto le = WithExifOrientation(bare, o, false), be = WithExifOrientation(bare, o, true);
        CHECK(Pixels::JpegExifOrientation(le.data(), le.size()) == o);
        CHECK(Pixels::JpegExifOrientation(be.data(), be.size()) == o);
    }
    auto bad = WithExifOrientation(bare, 9, false);   // ungültiger Wert
    CHECK(Pixels::JpegExifOrientation(bad.data(), bad.size()) == 1);
    auto cut = WithExifOrientation(bare, 6, false);
    cut.resize(20);   // abgeschnitten
    CHECK(Pixels::JpegExifOrientation(cut.data(), cut.size()) == 1);
    // APP0 (JFIF) vor dem EXIF-Block
    auto jfif = WithExifOrientation(bare, 3, true);
    const uint8_t app0[] = { 0xFF, 0xE0, 0, 7, 'J', 'F', 'I', 'F', 0 };
    jfif.insert(jfif.begin() + 2, app0, app0 + sizeof(app0));
    CHECK(Pixels::JpegExifOrientation(jfif.data(), jfif.size()) == 3);

    // Drehen und Spiegeln: 3 × 2, Pixelwert 1–6 zeilenweise
    //   1 2 3
    //   4 5 6
    const std::vector<std::vector<uint32_t>> expected = {
        { 1, 2, 3, 4, 5, 6 },   // 1
        { 3, 2, 1, 6, 5, 4 },   // 2 waagerecht gespiegelt
        { 6, 5, 4, 3, 2, 1 },   // 3 180°
        { 4, 5, 6, 1, 2, 3 },   // 4 senkrecht gespiegelt
        { 1, 4, 2, 5, 3, 6 },   // 5 transponiert (2 × 3)
        { 4, 1, 5, 2, 6, 3 },   // 6 90° im Uhrzeigersinn
        { 6, 3, 5, 2, 4, 1 },   // 7
        { 3, 6, 2, 5, 1, 4 },   // 8 90° gegen den Uhrzeigersinn
    };
    for (int o = 1; o <= 8; ++o) {
        std::vector<uint8_t> px(3 * 2 * 4);
        for (uint32_t i = 0; i < 6; ++i) {
            const uint32_t v = i + 1;
            memcpy(&px[i * 4], &v, 4);
        }
        int w = 3, h = 2;
        CHECK(Pixels::ApplyOrientation(px, w, h, o));
        CHECK(o >= 5 ? (w == 2 && h == 3) : (w == 3 && h == 2));
        std::vector<uint32_t> got(6);
        memcpy(got.data(), px.data(), 24);
        CHECK(got == expected[(size_t)o - 1]);
    }

    // Ganzes JPG: links rot, rechts blau, Ausrichtung 6 = 90° im Uhrzeigersinn
    // -> oben rot, unten blau, Breite und Höhe getauscht
    const int w = 32, h = 16;
    std::vector<uint8_t> src((size_t)w * h * 4);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            uint8_t* p = &src[((size_t)y * w + x) * 4];
            p[0] = x < w / 2 ? 0 : 255;
            p[1] = 0;
            p[2] = x < w / 2 ? 255 : 0;
            p[3] = 255;
        }
    std::vector<uint8_t> jpg;
    std::wstring err;
    CHECK(Converter::EncodeJpeg(src.data(), w, h, (size_t)w * 4, 95, jpg, err));
    ImageFile::Status st;
    auto img = ImageFile::LoadMemory(WithExifOrientation(jpg, 6, false), st, err);
    CHECK(img && img->Kind() == ImageKind::Jpeg && !img->HasAlpha());
    if (img) {
        CHECK(img->Width() == h && img->Height() == w);
        const uint8_t* top = img->Pixels() + ((size_t)4 * img->Width() + 8) * 4;
        const uint8_t* bottom = img->Pixels() + ((size_t)27 * img->Width() + 8) * 4;
        CHECK(top[2] > 200 && top[0] < 60);       // rot
        CHECK(bottom[0] > 200 && bottom[2] < 60); // blau
        std::vector<uint8_t> straight;
        int sw = 0, sh = 0;
        CHECK(ImageFile::DecodeStraight(img->FileData(), 0, straight, sw, sh, err) && sw == h && sh == w);
    }
}

void TestPixelOps()
{
    CHECK(Pixels::FitFactor(16384, 100, 16384) == 1);
    CHECK(Pixels::FitFactor(16385, 100, 16384) == 2);
    CHECK(Pixels::FitFactor(100, 40000, 16384) == 3);
    CHECK(Pixels::FitFactor(0, 0, 16384) == 1);

    // 5 × 3, Faktor 2 -> 3 × 2; Randblöcke mitteln nur vorhandene Pixel
    const int w = 5, h = 3;
    std::vector<uint8_t> px((size_t)w * h * 4);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
            for (int c = 0; c < 4; ++c) px[((size_t)y * w + x) * 4 + c] = (uint8_t)(y * 50 + x * 10 + c);
    std::vector<uint8_t> out;
    int ow = 0, oh = 0;
    CHECK(Pixels::DownscaleBox(px.data(), w, h, (size_t)w * 4, 2, out, ow, oh));
    CHECK(ow == 3 && oh == 2 && out.size() == 3 * 2 * 4);
    if (out.size() == 24) {
        CHECK(out[0] == 30 && out[3] == 33);   // (0+10+50+60) / 4 = 30
        CHECK(out[8] == 65);                   // x = 4, y = 0..1: (40 + 90) / 2
        CHECK(out[12] == 105);                 // x = 0..1, y = 2: (100 + 110) / 2
        CHECK(out[20] == 140);                 // nur Pixel (4, 2)
    }
    CHECK(!Pixels::DownscaleBox(nullptr, 1, 1, 4, 2, out, ow, oh));
}

void TestGifCanvas()
{
    const auto bgra = [](uint8_t b, uint8_t g, uint8_t r, uint8_t a) { return std::vector<uint8_t>{ b, g, r, a }; };
    const auto at = [](const Pixels::GifCanvas& c, int x, int y) {
        const uint8_t* p = c.Pixels() + ((size_t)y * c.Width() + x) * 4;
        return std::vector<uint8_t>{ p[0], p[1], p[2], p[3] };
    };
    const auto red = bgra(0, 0, 255, 255), green = bgra(0, 255, 0, 255), blue = bgra(255, 0, 0, 255),
               white = bgra(255, 255, 255, 255), clear = bgra(0, 0, 0, 0);
    Pixels::GifCanvas c;
    CHECK(!c.Init(0, 3));
    CHECK(c.Init(4, 2));
    CHECK(at(c, 0, 0) == clear && at(c, 3, 1) == clear);

    // A: ganz rot, stehen lassen
    std::vector<uint8_t> a;
    for (int i = 0; i < 8; ++i) a.insert(a.end(), red.begin(), red.end());
    Pixels::GifCanvas::Frame f;
    f.width = 4; f.height = 2; f.disposal = 1; f.bgra = a.data(); f.stride = 16;
    CHECK(c.Draw(f));
    CHECK(at(c, 0, 0) == red && at(c, 3, 1) == red);

    // B bei (1,0), 2 × 1: grün und durchsichtig; danach Fläche leeren
    std::vector<uint8_t> b = green;
    b.insert(b.end(), clear.begin(), clear.end());
    f = {};
    f.left = 1; f.width = 2; f.height = 1; f.disposal = 2; f.bgra = b.data(); f.stride = 8;
    CHECK(c.Draw(f));
    CHECK(at(c, 1, 0) == green && at(c, 2, 0) == red);   // durchsichtig: Rot scheint durch

    // C bei (0,1), blau; vorher wird B geleert; danach Zustand vor C wiederherstellen
    f = {};
    f.top = 1; f.width = 1; f.height = 1; f.disposal = 3; f.bgra = blue.data(); f.stride = 4;
    CHECK(c.Draw(f));
    CHECK(at(c, 1, 0) == clear && at(c, 2, 0) == clear);   // Entsorgung 2 von B
    CHECK(at(c, 0, 1) == blue && at(c, 0, 0) == red);

    // D bei (3,1), weiß; vorher wird C zurückgenommen
    f = {};
    f.left = 3; f.top = 1; f.width = 1; f.height = 1; f.bgra = white.data(); f.stride = 4;
    CHECK(c.Draw(f));
    CHECK(at(c, 0, 1) == red && at(c, 3, 1) == white && at(c, 1, 0) == clear);

    // Teilweise außerhalb: wird beschnitten
    std::vector<uint8_t> wide;
    for (int i = 0; i < 6; ++i) wide.insert(wide.end(), green.begin(), green.end());
    f = {};
    f.left = 2; f.top = 1; f.width = 3; f.height = 2; f.bgra = wide.data(); f.stride = 12;
    CHECK(c.Draw(f));
    CHECK(at(c, 2, 1) == green && at(c, 3, 1) == green && at(c, 1, 1) == red);
    // Ganz außerhalb: nichts passiert
    f.left = 10;
    CHECK(c.Draw(f));

    c.Reset();
    CHECK(at(c, 0, 0) == clear && at(c, 3, 1) == clear);
}

// GIF aus Frames in einer Farbe (BGRA) je Bild
std::vector<uint8_t> MakeGif(int w, int h, const std::vector<std::vector<uint8_t>>& colors,
                             const std::vector<int>& durations, int loops)
{
    Converter::GifWriter gw;
    std::wstring err;
    std::vector<uint8_t> out;
    if (!gw.Begin(w, h, colors.size() > 1, loops, err)) return out;
    for (size_t i = 0; i < colors.size(); ++i) {
        std::vector<uint8_t> px;
        for (int p = 0; p < w * h; ++p) px.insert(px.end(), colors[i].begin(), colors[i].end());
        if (!gw.AddFrame(px.data(), (size_t)w * 4, durations[i], err)) return {};
    }
    gw.Finish(out, err);
    return out;
}

void TestLoadFormats()
{
    std::wstring err;
    ImageFile::Status st;

    // PNG mit allen Alpha-Stufen
    const int w = 64, h = 16;
    const auto src = AlphaPattern(w, h);
    std::vector<uint8_t> png, back;
    CHECK(Converter::EncodePng(src.data(), w, h, (size_t)w * 4, false, png, err));
    auto img = ImageFile::LoadMemory(png, st, err);
    CHECK(st == ImageFile::Status::Ok && img && img->Kind() == ImageKind::Png);
    int bw = 0, bh = 0;
    if (img) {
        CHECK(img->Width() == w && img->Height() == h && img->HasAlpha() && !img->IsAnimated());
        bool premulOk = true;
        for (size_t i = 0; i < src.size(); i += 4) {
            const uint8_t* p = img->Pixels() + i;
            for (int c = 0; c < 3; ++c)
                if (std::abs((int)p[c] - (int)((src[i + c] * src[i + 3] + 127) / 255)) > 1) premulOk = false;
            if (p[3] != src[i + 3]) premulOk = false;
        }
        CHECK(premulOk);
        CHECK(ImageFile::DecodeStraight(img->FileData(), 0, back, bw, bh, err) && back == src);
        CHECK(!ImageFile::DecodeStraight(img->FileData(), 1, back, bw, bh, err) && !err.empty());
    }
    // Deckendes PNG: kein Alpha
    auto opaque = src;
    for (size_t i = 3; i < opaque.size(); i += 4) opaque[i] = 255;
    CHECK(Converter::EncodePng(opaque.data(), w, h, (size_t)w * 4, true, png, err));
    img = ImageFile::LoadMemory(png, st, err);
    CHECK(img && !img->HasAlpha());

    // JPG
    const auto photo = NoisyPhoto(96, 64);
    std::vector<uint8_t> jpg;
    CHECK(Converter::EncodeJpeg(photo.data(), 96, 64, 96 * 4, 90, jpg, err));
    img = ImageFile::LoadMemory(jpg, st, err);
    CHECK(img && img->Kind() == ImageKind::Jpeg && img->Width() == 96 && img->Height() == 64 && !img->HasAlpha());

    // JPEG 2000: JP2-Datei und reiner Codestream
    std::vector<uint8_t> jp2;
    CHECK(Converter::EncodeJp2(src.data(), w, h, (size_t)w * 4, false, 100, jp2, err));
    img = ImageFile::LoadMemory(jp2, st, err);
    CHECK(img && img->Kind() == ImageKind::Jp2 && img->HasAlpha() && img->Width() == w);
    if (img) CHECK(ImageFile::DecodeStraight(img->FileData(), 0, back, bw, bh, err) && back == src);
    size_t box = std::string::npos;
    for (size_t i = 4; i + 4 <= jp2.size(); ++i)
        if (memcmp(&jp2[i], "jp2c", 4) == 0) {
            box = i;
            break;
        }
    CHECK(box != std::string::npos);
    if (box != std::string::npos) {
        const std::vector<uint8_t> j2k(jp2.begin() + (ptrdiff_t)box + 4, jp2.end());
        img = ImageFile::LoadMemory(j2k, st, err);
        CHECK(img && img->Kind() == ImageKind::Jp2);
        if (img) CHECK(ImageFile::DecodeStraight(img->FileData(), 0, back, bw, bh, err) && back == src);
    }

    // Animiertes GIF: rot, durchsichtig, blau; 100/200/300 ms; dreimal
    const std::vector<uint8_t> red = { 0, 0, 255, 255 }, none = { 0, 0, 0, 0 }, blue = { 255, 0, 0, 255 };
    const auto gif = MakeGif(8, 6, { red, none, blue }, { 100, 200, 300 }, 3);
    img = ImageFile::LoadMemory(gif, st, err);
    CHECK(img && img->Kind() == ImageKind::Gif);
    if (img) {
        CHECK(img->IsAnimated() && img->FrameCount() == 3 && img->LoopCount() == 3 && img->HasAlpha());
        CHECK(img->Width() == 8 && img->Height() == 6);
        const auto color = [&]() { const uint8_t* p = img->Pixels(); return std::vector<uint8_t>{ p[0], p[1], p[2], p[3] }; };
        CHECK(img->FrameIndex() == 0 && img->FrameDurationMs() == 100 && color() == red);
        CHECK(img->Advance() && img->FrameDurationMs() == 200 && color() == none);   // Entsorgung 2: leer
        CHECK(img->Advance() && img->FrameDurationMs() == 300 && color() == blue);
        int frames = 3;
        while (img->Advance()) ++frames;
        CHECK(frames == 9);   // drei Durchläufe
    }
    int calls = 0;
    std::vector<int> durations;
    CHECK(ImageFile::ForEachStraightFrame(
        gif,
        [&](const ImageFile::StraightFrame& f) {
            ++calls;
            durations.push_back(f.durationMs);
            return f.count == 3 && f.loopCount == 3 && f.width == 8 && f.height == 6;
        },
        err));
    CHECK(calls == 3 && (durations == std::vector<int>{ 100, 200, 300 }));
    CHECK(ImageFile::DecodeStraight(gif, 2, back, bw, bh, err) && bw == 8 && back[0] == 255 && back[3] == 255);
    CHECK(!ImageFile::DecodeStraight(gif, 3, back, bw, bh, err));
    // GIF nach GIF: Wiederholungen bleiben
    std::vector<uint8_t> again;
    CHECK(Converter::EncodeGifFromFile(gif, nullptr, again, err));
    CHECK(NetscapeLoopsIn(again) == 2);
    // Wiederholungen: endlos, einmal
    img = ImageFile::LoadMemory(MakeGif(4, 4, { red, blue }, { 50, 50 }, 0), st, err);
    CHECK(img && img->LoopCount() == 0);
    img = ImageFile::LoadMemory(MakeGif(4, 4, { red, blue }, { 50, 50 }, 1), st, err);
    CHECK(img && img->LoopCount() == 1);
    if (img) CHECK(img->Advance() && !img->Advance());
    // Ein anderer Anwendungsblock (etwa XMP) vor dem NETSCAPE-Block
    auto withApp = MakeGif(4, 4, { red, blue }, { 50, 50 }, 0);
    for (size_t i = 0; i + 14 <= withApp.size(); ++i)
        if (withApp[i] == 0x21 && withApp[i + 1] == 0xFF && memcmp(&withApp[i + 3], "NETSCAPE2.0", 11) == 0) {
            const uint8_t other[] = { 0x21, 0xFF, 0x0B, 'X', 'M', 'P', ' ', 'D', 'a', 't', 'a', 'X', 'M', 'P',
                                      3, 'a', 'b', 'c', 0 };
            withApp.insert(withApp.begin() + (ptrdiff_t)i, other, other + sizeof(other));
            break;
        }
    img = ImageFile::LoadMemory(withApp, st, err);
    CHECK(img && img->FrameCount() == 2 && img->LoopCount() == 0);
    // Standbild-GIF
    img = ImageFile::LoadMemory(MakeGif(4, 4, { red }, { 0 }, 0), st, err);
    CHECK(img && !img->IsAnimated() && !img->HasAlpha());

    // Abgeschnittene Dateien: Fehler mit Grund oder (Animation) die lesbaren
    // Frames, nie ein Absturz
    const std::vector<uint8_t>* files[] = { &png, &jpg, &jp2, &gif };
    for (const std::vector<uint8_t>* file : files) {
        auto whole = ImageFile::LoadMemory(*file, st, err);
        CHECK(whole && !whole->Incomplete());
        auto half = ImageFile::LoadMemory(std::vector<uint8_t>(file->begin(), file->begin() + (ptrdiff_t)file->size() / 2),
                                          st, err);
        CHECK(!half || half->Incomplete());   // lesbar, aber als unvollständig erkannt
        for (size_t keep : { file->size() / 2, (size_t)20, (size_t)8 }) {
            std::vector<uint8_t> part(file->begin(), file->begin() + (ptrdiff_t)std::min(keep, file->size()));
            err.clear();
            auto p = ImageFile::LoadMemory(part, st, err);
            CHECK(p ? st == ImageFile::Status::Ok : (st != ImageFile::Status::Ok && (st == ImageFile::Status::Unsupported || !err.empty())));
            if (p)
                for (int i = 0; i < 10 && p->Advance(); ++i) {
                }
        }
    }
}

// webptest --dump datei ordner: Datei wie der Betrachter laden, Angaben
// ausgeben und jeden Frame (gerades Alpha, wie gezeigt) als frame_NNN.png
// ablegen; zum Vergleich mit anderen Programmen.
int Dump(const wchar_t* path, const wchar_t* outDir)
{
    ImageFile::Status st;
    std::wstring err;
    auto img = ImageFile::LoadFile(path, st, err);
    if (!img) {
        std::printf("Laden fehlgeschlagen (%d): %ls\n", (int)st, err.c_str());
        return 1;
    }
    std::printf("%ls %dx%d alpha=%d frames=%d loops=%d\n", ImageFile::KindName(img->Kind()), img->Width(),
                img->Height(), (int)img->HasAlpha(), img->FrameCount(), img->LoopCount());
    const bool ok = ImageFile::ForEachStraightFrame(
        img->FileData(),
        [&](const ImageFile::StraightFrame& f) {
            std::vector<uint8_t> png;
            std::wstring e;
            if (!Converter::EncodePng(f.pixels, f.width, f.height, (size_t)f.width * 4, false, png, e)) return false;
            wchar_t name[32];
            swprintf_s(name, L"\\frame_%03d.png", f.index);
            std::printf("frame %d %dms\n", f.index, f.durationMs);
            return Converter::WriteFileReplacing(std::wstring(outDir) + name, png, e);
        },
        err);
    if (!ok) std::printf("Fehler: %ls\n", err.c_str());
    return ok ? 0 : 1;
}

// webptest --sizes datei.webp [ordner]: Dateigrößen und Zeiten je Format und
// Qualität; mit Ordner werden q50.jp2, q100.jp2 und bild.gif dort abgelegt.
int MeasureSizes(const wchar_t* path, const wchar_t* outDir)
{
    ImageFile::Status st;
    std::wstring err;
    auto img = ImageFile::LoadFile(path, st, err);
    if (!img) {
        std::printf("Laden fehlgeschlagen: %ls\n", err.c_str());
        return 1;
    }
    std::vector<uint8_t> px;
    int w = 0, h = 0;
    if (!ImageFile::DecodeStraight(img->FileData(), 0, px, w, h, err)) return 1;
    const bool opaque = Converter::IsOpaque(px.data(), w, h, (size_t)w * 4);
    std::printf("%dx%d, %s, WebP %zu Bytes\n", w, h, opaque ? "deckend" : "mit Alpha", img->FileData().size());
    const auto psnr = [&](const std::vector<uint8_t>& d) {
        double se = 0;
        for (size_t i = 0; i < px.size(); i += 4)
            for (int c = 0; c < 4; ++c) {
                const double e = (double)d[i + c] - px[i + c];
                se += e * e;
            }
        const double mse = se / ((double)w * h * 4);
        return mse <= 0 ? 99.0 : 10.0 * std::log10(255.0 * 255.0 / mse);
    };
    for (int q : { 1, 10, 25, 40, 50, 60, 75, 85, 90, 95, 99, 100 }) {
        std::vector<uint8_t> jp2, back, jpg;
        const ULONGLONG t0 = GetTickCount64();
        if (!Converter::EncodeJp2(px.data(), w, h, (size_t)w * 4, opaque, q, jp2, err)) {
            std::printf("q=%d: %ls\n", q, err.c_str());
            continue;
        }
        const ULONGLONG t1 = GetTickCount64();
        int bw = 0, bh = 0;
        Converter::DecodeJp2(jp2, false, back, bw, bh, err);
        const ULONGLONG t2 = GetTickCount64();
        Converter::EncodeJpeg(img->Pixels(), w, h, (size_t)w * 4, q, jpg, err);
        std::vector<uint8_t> jback;
        Converter::Decode(jpg, false, jback, bw, bh, err);
        std::printf("q=%3d  JP2 %9zu Bytes  %5.1f dB  (Ziel %4.1f)  kodiert %4llu ms, dekodiert %4llu ms | JPG %9zu Bytes  %5.1f dB\n",
                    q, jp2.size(), back.size() == px.size() ? psnr(back) : 0.0,
                    q < 100 ? Jpeg2000::PsnrForQuality(q) : 0.0, t1 - t0, t2 - t1, jpg.size(),
                    jback.size() == px.size() ? psnr(jback) : 0.0);
        if (outDir && (q == 50 || q == 100))
            Converter::WriteFileReplacing(std::wstring(outDir) + L"\\q" + std::to_wstring(q) + L".jp2", jp2, err);
    }
    std::vector<uint8_t> gif;
    const ULONGLONG t0 = GetTickCount64();
    const bool gifOk = Converter::EncodeGifFromFile(img->FileData(), nullptr, gif, err);
    std::printf("GIF: %s, %zu Bytes, %llu ms (%d Frames)\n", gifOk ? "ok" : "FEHLER", gif.size(),
                GetTickCount64() - t0, img->FrameCount());
    if (!gifOk) std::printf("  %ls\n", err.c_str());
    if (outDir && gifOk) Converter::WriteFileReplacing(std::wstring(outDir) + L"\\bild.gif", gif, err);
    return 0;
}

} // namespace

int wmain(int argc, wchar_t** argv)
{
    Converter::ComScope com(false);
    if ((argc == 3 || argc == 4) && wcscmp(argv[1], L"--sizes") == 0)
        return MeasureSizes(argv[2], argc == 4 ? argv[3] : nullptr);
    if (argc == 4 && wcscmp(argv[1], L"--dump") == 0) return Dump(argv[2], argv[3]);
    TestLosslessAlpha();
    TestLossyOpaque();
    TestAnimation();
    TestErrors();
    TestFit();
    TestResizeRefits();
    TestZoomKeepsAnchor();
    TestZoomSteps();
    TestPanClamp();
    TestResizeKeepsCenter();
    TestStraightDecode();
    TestPngRoundTrip();
    TestJpeg();
    TestJpeg2000();
    TestGif();
    TestFormats();
    TestSniff();
    TestBanner();
    TestOrientation();
    TestPixelOps();
    TestGifCanvas();
    TestLoadFormats();
    TestWriteFile();
    TestFolderNav();
    TestTexts();
    std::printf("%d Prüfungen, %d fehlgeschlagen\n", g_checks, g_failed);
    return g_failed ? 1 : 0;
}
