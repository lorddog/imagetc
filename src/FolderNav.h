/**
 * WebpTC — Total Commander WLX plugin for viewing WebP images.
 *
 * Copyright (c) 2026 LordDog
 * Open source — feel free to use, modify, and distribute.
 * Credits are appreciated but not required.
 *
 * Blättern im Ordner: die Bilddateien neben der gezeigten Datei finden und
 * die nächste bzw. vorherige wählen. Am Ende geht es vorn weiter und umgekehrt.
 */
#pragma once
#include <string>
#include <vector>

namespace FolderNav {

// Gleicher Dateiname (Groß-/Kleinschreibung egal, wie im Dateisystem)
bool SameName(const std::wstring& a, const std::wstring& b);

// Endung eines Formats, das das Plugin anzeigt (dieselbe Liste wie für TC)
bool IsImageName(const std::wstring& name);

// Reihenfolge wie im Explorer: Groß-/Kleinschreibung egal, Zahlen nach Wert
// ("bild2" vor "bild10"). Ergebnis < 0, 0 oder > 0 wie wcscmp.
int Compare(const std::wstring& a, const std::wstring& b);

// Namen der Bilddateien in 'folder' (mit abschließendem \), sortiert mit
// Compare. Versteckte Dateien fehlen, außer 'keep' (die gerade gezeigte).
std::vector<std::wstring> ListImages(const std::wstring& folder, const std::wstring& keep);

// Position des Nachbarn von 'current' in 'names': dir > 0 der nächste,
// sonst der vorherige. Fehlt 'current' (etwa gelöscht), zählt die Stelle, an
// der es stünde. wrapped: über das Ende bzw. den Anfang hinaus.
// −1, wenn 'names' leer ist.
int Neighbor(const std::vector<std::wstring>& names, const std::wstring& current, int dir, bool& wrapped);

} // namespace FolderNav
