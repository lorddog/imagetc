/**
 * WebpTC — Total Commander WLX plugin for viewing WebP images.
 *
 * Copyright (c) 2026 LordDog
 * Open source — feel free to use, modify, and distribute.
 * Credits are appreciated but not required.
 *
 * Farben: Hintergrund wie das Hauptfenster von Total Commander (wincmd.ini
 * [Colors] bzw. [ColorsDark] im Darkmode). Durchsichtige Bildteile liegen auf
 * einem dezenten Schachbrett.
 */
#pragma once
#include <windows.h>

struct Palette {
    bool     dark = false;
    COLORREF bg, fg;
    COLORREF checkA, checkB;   // Schachbrett unter durchsichtigen Pixeln
};

namespace Theme {

// Ist Total Commander gerade im Darkmode? Bevorzugt aus den ShowFlags
// (lcp_darkmode), sonst aus wincmd.ini DarkMode=0/1/2.
bool    TcIsDark(int showFlags);
Palette Make(bool tcDark);

COLORREF Blend(COLORREF a, COLORREF b, double t);

} // namespace Theme
