# Third-Party Notices

WebpTC enthält folgende Komponenten (statisch in die DLL gelinkt):

| Komponente | Verwendung | Lizenz | Lizenztext |
|---|---|---|---|
| [libwebp](https://chromium.googlesource.com/webm/libwebp) 1.6.0 | WebP dekodieren (Standbilder und Animationen) | BSD-3-Clause, plus Patentgewährung | `licenses/libwebp-COPYING.txt`, `licenses/libwebp-PATENTS.txt` |
| [OpenJPEG](https://www.openjpeg.org/) 2.5.4 | Umwandeln nach JPEG 2000 und dessen Vorschau | BSD-2-Clause | `licenses/openjpeg-LICENSE.txt` |

Zur Darstellung werden Direct2D und DirectWrite von Windows verwendet, zum
Umwandeln nach PNG, JPG und GIF die Windows Imaging Component (WIC). Sie sind
Teil des Betriebssystems und nicht Teil dieses Pakets.
