/**
 * WebpTC — Total Commander WLX plugin for viewing WebP images.
 *
 * Copyright (c) 2026 LordDog
 * Open source — feel free to use, modify, and distribute.
 * Credits are appreciated but not required.
 *
 * GameCube-Banner (opening.bnr): ein Bild mit 96 × 32 Pixeln im Format
 * RGB5A3, abgelegt in Kacheln zu 4 × 4 Pixeln, dahinter Spielname, Hersteller
 * und Beschreibung. BNR1 hat die Texte einmal, BNR2 in sechs Sprachen (nur
 * bei manchen europäischen Spielen); das Bild ist bei beiden gleich
 * aufgebaut. Wii-Banner sind
 * ein anderes Format (Archiv mit Animation) und werden nicht erkannt.
 */
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace GcnBanner {

constexpr int kWidth = 96, kHeight = 32;

// "BNR1" oder "BNR2" am Dateianfang
bool IsBanner(const uint8_t* data, size_t size);

// Bannerbild als BGRA, Zeilenabstand w * 4, vormultipliziert oder nicht.
// false: kein Banner oder Bilddaten unvollständig (error nennt den Grund).
bool Decode(const uint8_t* data, size_t size, bool premultiplied, std::vector<uint8_t>& pixels, int& w, int& h,
            std::wstring& error);

} // namespace GcnBanner
