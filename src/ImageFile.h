/**
 * WebpTC — Total Commander WLX plugin for viewing WebP images.
 *
 * Copyright (c) 2026 LordDog
 * Open source — feel free to use, modify, and distribute.
 * Credits are appreciated but not required.
 *
 * Bilddatei dekodieren: WebP (libwebp), PNG, JPG und GIF (WIC, Teil von
 * Windows), JPEG 2000 (OpenJPEG) und GameCube-Banner (.bnr, eigener
 * Dekoder). Das Format wird am Inhalt erkannt,
 * nicht an der Endung. Standbilder werden einmal dekodiert, Animationen
 * (WebP, GIF) Frame für Frame beim Abspielen. Pixel immer als BGRA mit
 * vormultipliziertem Alpha (passt direkt zu Direct2D).
 *
 * WIC braucht COM; die Funktionen hier initialisieren es bei Bedarf selbst
 * (auch für die Lebensdauer eines animierten GIFs).
 */
#pragma once
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

enum class ImageKind { None, WebP, Png, Jpeg, Gif, Jp2, Bnr };

class ImageFile {
public:
    enum class Status { Ok, Unsupported, Error };

    // Format am Dateianfang erkennen; None = keins der bekannten Formate.
    static ImageKind Sniff(const uint8_t* data, size_t size);
    // "WebP", "PNG", "JPG", "GIF", "JPEG 2000", "GameCube banner" (übersetzt)
    static const wchar_t* KindName(ImageKind k);

    // Status::Unsupported: kein bekanntes Bildformat (TC soll einen anderen
    // Viewer nehmen). Status::Error: erkannt, aber nicht lesbar; error
    // enthält den Grund.
    static std::unique_ptr<ImageFile> LoadFile(const std::wstring& path, Status& status, std::wstring& error);
    static std::unique_ptr<ImageFile> LoadMemory(std::vector<uint8_t> data, Status& status, std::wstring& error);

    ~ImageFile();
    ImageFile(const ImageFile&) = delete;
    ImageFile& operator=(const ImageFile&) = delete;

    ImageKind Kind() const { return m_kind; }
    int  Width() const { return m_width; }
    int  Height() const { return m_height; }
    // Kann durchsichtige Pixel enthalten (bei Animationen immer true).
    bool HasAlpha() const { return m_hasAlpha; }
    // Mehr als ein Frame
    bool IsAnimated() const { return m_anim != nullptr; }
    int  FrameCount() const { return m_frameCount; }
    // Wiederholungen laut Datei, 0 = endlos
    int  LoopCount() const { return m_loopCount; }
    // Datei endet vorzeitig (abgeschnitten): gezeigt wird der lesbare Teil.
    // Windows dekodiert solche PNG/JPG/GIF ohne Fehler, der Rest bleibt leer.
    bool Incomplete() const { return m_incomplete; }

    // Aktuelles Bild: Width() * Height() Pixel BGRA (vormultipliziert),
    // Zeilenabstand Width() * 4. Gültig bis zum nächsten Advance().
    const uint8_t* Pixels() const { return m_frame; }
    size_t         Stride() const { return (size_t)m_width * 4; }
    int            FrameIndex() const { return m_frameIndex; }
    // Anzeigedauer des aktuellen Frames in ms (Werte ≤ 10 ms gelten wie in
    // Browsern als 100 ms).
    int            FrameDurationMs() const { return m_durationMs; }

    // Nächster Frame der Animation; nach dem letzten Frame wieder der erste.
    // false: keine Animation, alle Wiederholungen gespielt oder Fehler.
    bool Advance();

    // Dateiinhalt
    const std::vector<uint8_t>& FileData() const { return m_data; }

    // Frame frameIndex (0 = erster) mit nicht vormultipliziertem Alpha neu
    // dekodieren: BGRA, Zeilenabstand w * 4, wie angezeigt (JPG gedreht laut
    // EXIF, GIF-Frames zusammengesetzt). Für verlustfreies PNG (das
    // Rückrechnen aus vormultipliziertem Alpha wäre bei halbdurchsichtigen
    // Pixeln ungenau).
    static bool DecodeStraight(const std::vector<uint8_t>& data, int frameIndex, std::vector<uint8_t>& out, int& w,
                               int& h, std::wstring& error);

    // Alle Frames nacheinander mit nicht vormultipliziertem Alpha (für das
    // animierte GIF), ohne alle gleichzeitig im Speicher zu halten. pixels
    // gilt nur während des Aufrufs von fn. Standbilder: ein Frame.
    struct StraightFrame {
        const uint8_t* pixels;
        int            width, height;   // Zeilenabstand width * 4
        int            index, count;
        int            durationMs;      // laut Datei (0 bei Standbildern)
        int            loopCount;       // 0 = endlos
    };
    // fn gibt false zurück = abbrechen; dann ist das Ergebnis false und error leer.
    static bool ForEachStraightFrame(const std::vector<uint8_t>& data,
                                     const std::function<bool(const StraightFrame&)>& fn, std::wstring& error);

    struct Anim;   // Frame-Quelle einer Animation (WebP oder GIF)

private:
    ImageFile() = default;
    bool LoadWebp(std::wstring& error);
    bool LoadGif(std::wstring& error);
    bool LoadStill(std::wstring& error);
    // Animation übernehmen und den ersten Frame zeigen; mit nur einem Frame
    // wird daraus ein Standbild.
    bool StartAnimation(std::unique_ptr<Anim> anim, std::wstring& error);
    bool NextFrame(std::wstring& error);

    ImageKind            m_kind = ImageKind::None;
    std::vector<uint8_t> m_data;     // Dateiinhalt (bei Animationen weiter gebraucht)
    std::vector<uint8_t> m_pixels;   // Standbild
    std::unique_ptr<Anim> m_anim;
    const uint8_t*       m_frame = nullptr;
    int  m_width = 0, m_height = 0;
    bool m_hasAlpha = false;
    bool m_incomplete = false;
    int  m_frameCount = 1;
    int  m_loopCount = 0;
    int  m_frameIndex = 0;
    int  m_durationMs = 0;
    int  m_loopsDone = 0;
};
