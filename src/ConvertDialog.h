/**
 * WebpTC — Total Commander WLX plugin for viewing WebP images.
 *
 * Copyright (c) 2026 LordDog
 * Open source — feel free to use, modify, and distribute.
 * Credits are appreciated but not required.
 *
 * Dialog "Umwandeln" (Alt+S): Format wählen (PNG, JPG, JPEG 2000, GIF), bei
 * JPG und JPEG 2000 die Qualität, Vorschau des Ergebnisses mit Zoom, dann
 * speichern. Kodiert wird in einem eigenen Thread, die Oberfläche bleibt
 * bedienbar.
 */
#pragma once
#include <windows.h>
#include <cstdint>
#include <string>
#include <vector>
#include "ImageFile.h"

// Alles, was der Dialog braucht, als Kopie: der Betrachter darf
// währenddessen weiterlaufen, ein anderes Bild laden oder geschlossen werden.
struct ConvertSource {
    std::wstring         path;
    ImageKind            kind = ImageKind::WebP;
    std::vector<uint8_t> fileData;   // Bilddatei (für verlustfreies PNG neu dekodiert)
    std::vector<uint8_t> pixels;     // angezeigtes Bild: BGRA vormultipliziert, Zeilenabstand width * 4
    int  width = 0, height = 0;
    bool hasAlpha = false;
    int  frameIndex = 0, frameCount = 1;   // frameCount > 1: Animation
};

struct ConvertResult {
    bool         saved = false;
    std::wstring path;
    uint64_t     bytes = 0;
};

namespace ConvertDialog {

bool RegisterClasses(HINSTANCE hInst);
void UnregisterClasses(HINSTANCE hInst);

// Modal über owner (so lange gesperrt). Kehrt zurück, wenn der Dialog zu ist,
// auch wenn owner dabei zerstört wurde.
ConvertResult Run(HWND owner, ConvertSource src, int showFlags);

} // namespace ConvertDialog
