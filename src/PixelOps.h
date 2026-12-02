/**
 * WebpTC — Total Commander WLX plugin for viewing WebP images.
 *
 * Copyright (c) 2026 LordDog
 * Open source — feel free to use, modify, and distribute.
 * Credits are appreciated but not required.
 *
 * Reine Pixelarbeit ohne Windows-Abhängigkeiten (dadurch einzeln testbar):
 * EXIF-Ausrichtung von JPG-Fotos, Verkleinern für die Anzeige und das
 * Zusammensetzen animierter GIFs. Pixel immer BGRA, 4 Byte je Pixel.
 */
#pragma once
#include <cstddef>
#include <cstdint>
#include <vector>

namespace Pixels {

// EXIF-Ausrichtung (Tag 274) aus einer JPG-Datei, 1–8; 1 = keine Drehung,
// auch wenn die Datei keine oder ungültige EXIF-Daten hat.
int JpegExifOrientation(const uint8_t* data, size_t size);

// Bild so drehen/spiegeln, wie es die EXIF-Ausrichtung verlangt. Bei 5–8
// tauschen Breite und Höhe. Zeilenabstand vorher und nachher w * 4.
// false nur bei Speichermangel (Bild bleibt dann unverändert).
bool ApplyOrientation(std::vector<uint8_t>& px, int& w, int& h, int orientation);

// Verkleinern um den ganzzahligen Faktor factor (Mittelwert je Block, für
// vormultipliziertes Alpha richtig). Randblöcke mitteln nur vorhandene Pixel.
// Ergebnis: ceil(w / factor) × ceil(h / factor), Zeilenabstand ow * 4.
bool DownscaleBox(const uint8_t* src, int w, int h, size_t stride, int factor, std::vector<uint8_t>& out, int& ow,
                  int& oh);

// Kleinster Faktor, mit dem w × h in maxSize × maxSize passt (1 = passt schon).
int FitFactor(int w, int h, int maxSize);

// Leinwand für animierte GIFs: setzt Teilbilder mit Versatz zusammen und
// wendet die Entsorgung (disposal) des jeweils vorigen Bildes an:
//   0/1 = stehen lassen, 2 = Fläche durchsichtig machen (wie Browser, nicht
//   die Hintergrundfarbe), 3 = Zustand vor dem Bild wiederherstellen.
// Pixel mit Alpha 0 im Teilbild lassen die Leinwand durchscheinen, alle
// anderen werden übernommen. Durchsichtige Stellen der Leinwand sind 0,0,0,0;
// die Leinwand gilt damit zugleich als vormultipliziert und als gerade.
class GifCanvas {
public:
    struct Frame {
        int            left = 0, top = 0, width = 0, height = 0;
        int            disposal = 0;
        const uint8_t* bgra = nullptr;   // width × height, Zeilenabstand stride
        size_t         stride = 0;
    };

    bool Init(int w, int h);   // false bei Speichermangel
    void Reset();              // wieder ganz durchsichtig (neuer Durchlauf)
    bool Draw(const Frame& f); // false bei Speichermangel (Entsorgung 3)

    const uint8_t* Pixels() const { return m_canvas.data(); }
    int            Width() const { return m_w; }
    int            Height() const { return m_h; }

private:
    void Clear(int x0, int y0, int x1, int y1);

    std::vector<uint8_t> m_canvas, m_saved;
    int  m_w = 0, m_h = 0;
    int  m_prevDisposal = 0;
    int  m_px0 = 0, m_py0 = 0, m_px1 = 0, m_py1 = 0;   // Fläche des vorigen Bildes
};

} // namespace Pixels
