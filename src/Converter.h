/**
 * WebpTC — Total Commander WLX plugin for viewing WebP images.
 *
 * Copyright (c) 2026 LordDog
 * Open source — feel free to use, modify, and distribute.
 * Credits are appreciated but not required.
 *
 * Umwandeln nach PNG, JPG und GIF mit WIC (Windows Imaging Component, Teil
 * von Windows), nach JPEG 2000 mit OpenJPEG (Jpeg2000.cpp). Alles im
 * Speicher: die Vorschau zeigt genau die Bytes, die später gespeichert
 * werden. COM muss im aufrufenden Thread initialisiert sein (siehe ComScope).
 */
#pragma once
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace Converter {

enum class Format { Png, Jpeg, Jp2, Gif };
constexpr int kFormatCount = 4;

struct FormatInfo {
    Format         fmt;
    const wchar_t* key;          // Einstellung ConvertFormat: png, jpg, jp2, gif
    const wchar_t* name;         // Anzeige: PNG, JPG, JPEG 2000, GIF
    const wchar_t* ext;          // vorgeschlagene Endung ohne Punkt
    const wchar_t* patterns;     // Filter im Speichern-Dialog
    const wchar_t* extensions;   // passende Endungen, durch ; getrennt
    bool           hasQuality;   // Qualitätsregler 1–100
};

const FormatInfo& Info(Format f);
// Format zum Einstellungswert (Groß-/Kleinschreibung egal); false = unbekannt
bool FormatFromKey(const std::wstring& key, Format& f);
// Passt die Endung (ohne Punkt) zum Format? "JPEG" passt zu Jpeg.
bool ExtensionFits(Format f, const std::wstring& ext);

// CoInitializeEx für die Lebensdauer des Objekts (gleicht nur aus, was es
// selbst initialisiert hat).
class ComScope {
public:
    explicit ComScope(bool multithreaded);
    ~ComScope();
    ComScope(const ComScope&) = delete;
    ComScope& operator=(const ComScope&) = delete;
private:
    bool m_uninit = false;
};

// Alle Pixelpuffer: BGRA, 4 Byte je Pixel, Zeilenabstand stride.

// Durchsichtige Stellen auf Weiß setzen (JPG kennt kein Alpha). Eingabe
// vormultipliziert, wie ImageFile sie liefert: Weiß + c' − a ist exakt.
// Ausgabe BGR, 3 Byte je Pixel, Zeilenabstand auf 4 Byte gerundet.
void FlattenOnWhite(const uint8_t* premulBgra, int w, int h, size_t stride, std::vector<uint8_t>& bgr,
                    size_t& bgrStride);

// Alle Pixel deckend (Alpha 255)?
bool IsOpaque(const uint8_t* bgra, int w, int h, size_t stride);

// quality 1–100. Eingabe vormultipliziert (wird auf Weiß gesetzt).
bool EncodeJpeg(const uint8_t* premulBgra, int w, int h, size_t stride, int quality, std::vector<uint8_t>& out,
                std::wstring& error);

// Eingabe mit nicht vormultipliziertem Alpha. opaque = true: 24 Bit ohne
// Alphakanal (kleiner), sonst 32 Bit mit Alpha.
bool EncodePng(const uint8_t* straightBgra, int w, int h, size_t stride, bool opaque, std::vector<uint8_t>& out,
               std::wstring& error);

// JPEG 2000 (JP2-Datei). Eingabe mit nicht vormultipliziertem Alpha;
// opaque = true: drei Kanäle, sonst vier mit Alphakanal. quality 100 =
// verlustfrei, darunter verlustbehaftet (siehe Jpeg2000.h).
bool EncodeJp2(const uint8_t* straightBgra, int w, int h, size_t stride, bool opaque, int quality,
               std::vector<uint8_t>& out, std::wstring& error);

// GIF, auch animiert: Begin, AddFrame je Bild, Finish. Jedes Bild bekommt
// eine eigene Palette mit bis zu 256 Farben (Fehlerverteilung); Pixel mit
// Alpha unter 50 % werden durchsichtig, die übrigen deckend. Jedes Bild
// deckt die ganze Fläche ab, lässt sich also einzeln dekodieren.
class GifWriter {
public:
    GifWriter();
    ~GifWriter();
    GifWriter(const GifWriter&) = delete;
    GifWriter& operator=(const GifWriter&) = delete;

    // loopCount wie in WebP: 0 = endlos, n = n-mal abspielen. animated =
    // false: Standbild ohne Wiederholungsangabe.
    bool Begin(int w, int h, bool animated, int loopCount, std::wstring& error);
    // durationMs wie in WebP (wird auf Hundertstelsekunden gerundet).
    bool AddFrame(const uint8_t* straightBgra, size_t stride, int durationMs, std::wstring& error);
    bool Finish(std::vector<uint8_t>& out, std::wstring& error);

    // WebP-Dauer in ms → GIF-Verzögerung in 1/100 s. Werte bis 10 ms
    // bleiben so klein, dass Browser sie wie bei WebP als 100 ms zeigen.
    static int DelayCs(int durationMs);
    // WebP-Wiederholungen → Wert im NETSCAPE-Block (dort zählen nur die
    // Wiederholungen nach dem ersten Abspielen); -1 = keinen Block schreiben.
    static int NetscapeLoops(int webpLoopCount);

private:
    struct Impl;
    std::unique_ptr<Impl> m;
};

// Ganze Bilddatei (WebP, PNG, JPG, GIF, JPEG 2000, GameCube-Banner) als GIF: ein Standbild
// oder alle Frames einer Animation mit ihren Zeiten und Wiederholungen.
// cancel wird vor jedem Frame gefragt; true = abbrechen (Ergebnis false,
// error leer).
bool EncodeGifFromFile(const std::vector<uint8_t>& file, const std::function<bool()>& cancel,
                       std::vector<uint8_t>& out, std::wstring& error);

// PNG/JPG/GIF-Bytes wieder lesen (WIC): BGRA, vormultipliziert (für
// Direct2D) oder nicht. frameIndex für animierte GIFs; frameCount (falls
// angegeben) erhält die Zahl der Bilder.
bool Decode(const std::vector<uint8_t>& bytes, bool premultiplied, std::vector<uint8_t>& pixels, int& w, int& h,
            std::wstring& error, unsigned frameIndex = 0, unsigned* frameCount = nullptr);

// JP2-Bytes wieder lesen (OpenJPEG), Ausgabe wie Decode.
bool DecodeJp2(const std::vector<uint8_t>& bytes, bool premultiplied, std::vector<uint8_t>& pixels, int& w, int& h,
               std::wstring& error);

// Erst in "<ziel>.webptc.tmp" schreiben, dann ersetzen: eine vorhandene
// Datei bleibt erhalten, wenn das Schreiben scheitert.
bool WriteFileReplacing(const std::wstring& path, const std::vector<uint8_t>& bytes, std::wstring& error);

// "980 Bytes", "12,3 KB", "456 KB", "1,23 MB" (Komma nur auf Deutsch)
std::wstring FormatBytes(uint64_t bytes);

// "C:\a\bild.webp" + Jpeg -> "bild.jpg"
std::wstring TargetFileName(const std::wstring& sourcePath, Format fmt);

} // namespace Converter
