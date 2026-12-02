/**
 * WebpTC — Total Commander WLX plugin for viewing WebP images.
 *
 * Copyright (c) 2026 LordDog
 * Open source — feel free to use, modify, and distribute.
 * Credits are appreciated but not required.
 *
 * JPEG 2000 (JP2-Datei) mit OpenJPEG, ganz im Speicher. Windows bringt
 * dafür keinen Codec mit.
 */
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace Jpeg2000 {

struct Options {
    bool  lossless = true;   // umkehrbare 5/3-Wavelet: Pixel exakt
    float psnr = 0.0f;       // verlustbehaftet: Ziel-Bildqualität in dB
};

// Qualität 1–100 wie beim Regler: 100 = verlustfrei, darunter ein Ziel in dB
double PsnrForQuality(int quality);
Options ForQuality(int quality);

// Eingabe BGRA mit nicht vormultipliziertem Alpha; alpha = false: nur die
// drei Farbkanäle.
bool Encode(const uint8_t* straightBgra, int w, int h, size_t stride, bool alpha, const Options& opt,
            std::vector<uint8_t>& out, std::wstring& error);

// JP2-Datei oder reiner Codestream (.j2k). Ausgabe BGRA, Zeilenabstand w * 4,
// vormultipliziert oder nicht. Unterabgetastete Kanäle und YCbCr werden
// umgerechnet; Farbprofile bleiben unbeachtet.
bool Decode(const uint8_t* data, size_t size, bool premultiplied, std::vector<uint8_t>& pixels, int& w, int& h,
            std::wstring& error);

} // namespace Jpeg2000
