# WebpTC

Ein [Total Commander](https://www.ghisler.com/) Lister-Plugin (WLX) zum Anzeigen
von Bildern – **WebP, PNG, JPG, GIF, JPEG 2000 und GameCube-Banner** – direkt
mit F3 oder in der Schnellansicht (Strg+Q).

Natives C++ mit statisch gelinktem [libwebp](https://chromium.googlesource.com/webm/libwebp)
und [OpenJPEG](https://www.openjpeg.org/); PNG, JPG und GIF liest und schreibt
die Windows Imaging Component (WIC), GameCube-Banner liest ein eigener kleiner
Dekoder. Darstellung über Direct2D. Keine
Abhängigkeiten außer Windows-Systembibliotheken, für 32 und 64 Bit.

- [English version](README.en.md)

> **Status:** Version 0.3

## Funktionen

- **Formate:** WebP, PNG, JPG, GIF und JPEG 2000 (`.jp2`, auch reiner
  Codestream `.j2k`). Erkannt wird am Inhalt, nicht an der Endung: Eine PNG-Datei
  namens `bild.webp` wird trotzdem richtig gezeigt.
- **GameCube-Banner** (`opening.bnr`, BNR1 und BNR2): das Bannerbild mit
  96 × 32 Pixeln und seiner Transparenz. Es öffnet bei 100 %; mit **+** oder
  dem Mausrad vergrößern, ab 400 % werden die Pixel exakt gezeigt. **Alt+S**
  speichert es z. B. als PNG. Die Texte im Banner (Spielname, Hersteller)
  zeigt das Plugin nicht. Wii-Banner sind ein anderes Format und werden nicht
  erkannt.
- **Passt beim Öffnen ins Fenster:** große Bilder werden so verkleinert, dass
  sie ganz sichtbar sind. Kleine Bilder bleiben bei 100 % (werden nicht
  hochskaliert). Solange eingepasst ist, folgt das Bild jeder Größenänderung
  des Fensters.
- **Zoomen** mit dem Mausrad (um den Mauszeiger herum) oder mit **+ / −**
  (um die Fenstermitte), in Stufen von 1 % bis 3200 %. Die Einpass-Größe ist
  selbst eine Stufe. Unten rechts erscheint kurz der aktuelle Zoom.
- **Verschieben** des gezoomten Bildes mit gedrückter linker Maustaste oder den
  Pfeiltasten. Das Bild lässt sich nicht über seinen Rand hinausschieben.
- **Blättern im Ordner** mit den Pfeiltasten, sobald das ganze Bild zu sehen
  ist: **→** / **↓** nächstes, **←** / **↑** vorheriges Bild. Nach dem letzten
  geht es mit dem ersten weiter und umgekehrt; ein kurzer Hinweis oben links
  zeigt das an. Reihenfolge wie im Explorer (`bild2` vor `bild10`). Dateien,
  die nur wie ein Bild heißen, und versteckte Dateien werden übersprungen. Der
  Lister-Titel zeigt die neue Datei. In der Schnellansicht blättert TC selbst
  über den Dateicursor; **N** / **P** von TC gehen weiter von der Datei aus, mit
  der der Lister geöffnet wurde.
- **Transparenz** wird auf einem dezenten Schachbrett gezeigt.
- **Animierte WebP- und GIF-Dateien** laufen ab, mit den Frame-Zeiten und
  Wiederholungen aus der Datei. GIF-Teilbilder werden wie im Browser
  zusammengesetzt (Versatz, Transparenz, Entsorgung).
- **JPG-Fotos** werden laut EXIF-Ausrichtung gedreht: Hochkant aufgenommene
  Fotos stehen aufrecht.
- **Abgeschnittene Dateien** (etwa unvollständig heruntergeladen): Der lesbare
  Teil wird gezeigt, mit kurzem Hinweis unten rechts. Was sich gar nicht lesen
  lässt, meldet das Plugin mit Grund.
- **Strg+C** kopiert das Bild (mit Alpha) in die Zwischenablage.
- **Alt+S** wandelt das Bild in PNG, JPG, JPEG 2000 oder GIF um, Animationen auch
  in ein animiertes GIF (siehe [Umwandeln](#umwandeln)).
- Farben und Darkmode wie das Hauptfenster von Total Commander.
- Deutsche oder englische Oberfläche, je nach Sprache von Total Commander.

## Tastatur und Maus

| Eingabe | Wirkung |
|---|---|
| Mausrad | Zoomen um den Mauszeiger |
| **+** / **−** (auch Ziffernblock) | Vergrößern / Verkleinern |
| **0** oder **\*** (Ziffernblock) | Ins Fenster einpassen |
| **/** (Ziffernblock) | Originalgröße (100 %) |
| Doppelklick | Eingepasst → 100 % an der Klickstelle, sonst → Einpassen |
| Linke Maustaste ziehen | Gezoomtes Bild verschieben |
| Pfeiltasten | Gezoomtes Bild verschieben |
| **→** / **↓** (ganzes Bild sichtbar) | Nächstes Bild im Ordner (nach dem letzten das erste) |
| **←** / **↑** (ganzes Bild sichtbar) | Vorheriges Bild im Ordner (vor dem ersten das letzte) |
| **Strg+C** | Bild kopieren |
| **Alt+S** | Umwandeln (PNG, JPG, JPEG 2000, GIF) |
| **F1** | Tastenübersicht |
| **N** / **P** | Nächste / vorherige Datei (Lister) |
| **Esc** | Lister schließen |

An den Lister weitergereicht werden außerdem **1**–**8** (Anzeigemodus),
**F3** / **F7** sowie **Strg+F** / **Strg+P**.

## Umwandeln

**Alt+S** öffnet den Dialog „Umwandeln“:

- **PNG:** verlustfrei, Pixel exakt wie im Original, Transparenz bleibt
  erhalten (auch halbdurchsichtige Stellen). Bilder ohne Transparenz werden
  als 24-Bit-PNG gespeichert.
- **JPG:** Qualität 1–100 per Schieberegler oder Zahl. Durchsichtige Stellen
  werden weiß (JPG kennt keine Transparenz).
- **JPEG 2000** (`.jp2`): Qualität 1–100, bei 100 verlustfrei. Transparenz
  bleibt erhalten. Bei Fotos oft deutlich kleiner als ein JPG gleicher
  Qualität, aber nicht jedes Programm öffnet JPEG 2000.
- **GIF:** höchstens 256 Farben je Bild, Verläufe werden gerastert. Ein Pixel
  ist ganz durchsichtig oder deckend (Grenze: 50 % Deckkraft). Animierte
  WebP- und GIF-Dateien werden zu animierten GIFs mit allen Bildern,
  Anzeigezeiten und Wiederholungen. Jedes Bild wird vollständig gespeichert;
  bei großen, langen Animationen wird das GIF deshalb um ein Vielfaches größer
  als eine WebP-Datei.
- **Vorschau** des Ergebnisses: Sie zeigt genau die Datei, die gespeichert
  wird, mit ihrer Größe. Mausrad zoomt, Doppelklick wechselt zwischen 100 %
  und eingepasst, Ziehen verschiebt. Beim Ändern von Format oder Qualität
  bleiben Zoom und Ausschnitt stehen, so lassen sich Details direkt
  vergleichen.
- Kodiert wird im Hintergrund, der Dialog bleibt bedienbar.
- **Speichern unter …** schlägt den Namen der Quelldatei mit neuer Endung im
  selben Ordner vor, bei gleichem Format `name (2).jpg` usw. (die Quelldatei
  selbst lässt sich nicht überschreiben), und fragt vor dem Überschreiben
  anderer Dateien. Bei Bildern aus Archiven (TC zeigt sie aus einem
  Temp-Ordner) öffnet der Dialog stattdessen den zuletzt benutzten Ordner.
- Bei Animationen speichern PNG, JPG und JPEG 2000 das gerade gezeigte Bild
  (der Dialog nennt die Nummer), GIF speichert alle.
- Format und Qualität (getrennt für JPG und JPEG 2000) merkt sich das Plugin
  für das nächste Mal.

Tasten im Dialog: **Alt+P** / **Alt+J** / **Alt+2** / **Alt+G** Format,
**Alt+Q** Qualität, **Alt+S** bzw. **Enter** speichern, **Esc** abbrechen. In
der Vorschau (mit Tab erreichbar) zoomen **+** / **−** / **0**, Pfeiltasten
verschieben.

Farbprofile (ICC) und Metadaten (EXIF, XMP) der Quelldatei werden nicht
übernommen; JPG-Fotos werden vorher laut EXIF gedreht, das Ergebnis steht also
richtig herum.

## Darstellung

- Beim Verkleinern skaliert Direct2D hochwertig kubisch (kein Flimmern bei
  feinen Mustern), bei leichtem Vergrößern kubisch. Bei genau 100 % und ab
  400 % werden die Pixel exakt gezeigt.
- Das Bild liegt im Speicher der Grafikkarte. Deren Grenze liegt fast immer bei
  16384 Pixeln je Seite. Größere Bilder (etwa Panoramen) zeigt das Plugin um
  einen ganzzahligen Faktor verkleinert: ganz, beim Hineinzoomen aber etwas
  weicher. Umgewandelt wird immer in voller Auflösung.
- Farbprofile (ICC) werden nicht angewendet. CMYK-JPGs (Druckvorlagen) werden
  ohne Farbprofil direkt nach RGB umgerechnet.
- In der 32-Bit-Version können sehr große Bilder am Arbeitsspeicher scheitern;
  das Plugin meldet das dann, statt abzustürzen.

## Sprache

Das Plugin richtet sich nach der Sprache von Total Commander
(**Konfiguration → Einstellungen → Sprache**, in `wincmd.ini` der Eintrag
`LanguageIni`): `WCMD_DEU.LNG` → Deutsch, alles andere → Englisch. Wer
unabhängig von TC eine feste Sprache möchte, setzt `Language=de` bzw.
`Language=en` (siehe [Einstellungen](#einstellungen)).

## Installation

1. `webptc.zip` in Total Commander öffnen (Enter) – TC bietet die Installation
   über `pluginst.inf` automatisch an.
2. Alternativ: unter **Konfiguration → Einstellungen → Plugins →
   Lister-Plugins** `webptc.wlx64` bzw. `webptc.wlx` hinzufügen.

TC bietet dem Plugin diese Endungen an: `webp`, `png`, `jpg`, `jpeg`, `jpe`,
`jfif`, `gif`, `jp2`, `j2k`, `j2c`, `jpc`, `jpf`, `jpx`, `bnr`. Welches Format
eine Datei hat, entscheidet das Plugin am Inhalt; passt er zu keinem der
Formate, nimmt TC einen anderen Viewer. Beschädigte Dateien zeigen eine Meldung
mit dem Grund. Das Schlüsselwort `MULTIMEDIA` vor der Liste gibt dem Plugin
Vorrang vor dem eingebauten Bildbetrachter von TC; ohne es zeigt TC PNG, JPG
und GIF selbst an.

Ob das Plugin ein Bild anzeigt, erkennt man an der Zoomanzeige unten rechts
beim Drehen des Mausrads und daran, dass **Alt+S** den Dialog „Umwandeln“
öffnet.

### Update, wenn neue Endungen dazugekommen sind

TC fragt die Endungsliste eines Plugins nur beim ersten Installieren ab und
merkt sich sie in der `wincmd.ini` (Abschnitt `[ListerPlugins]`, Eintrag
`n_detect`, n = Nummer des Plugins). Ein Ersetzen der DLL ändert daran nichts,
und auch ein erneutes Installieren von `webptc.zip` hat sie im Test nicht
erneuert. Dann bekommt das Plugin neue Endungen nicht angeboten: Bei einer
Installation, die nur WebP kannte, öffnet TC PNG, JPG und GIF weiter mit dem
eigenen Betrachter; bei einer, die noch keine GameCube-Banner kannte, öffnet
TC `.bnr`-Dateien nicht mit dem Plugin. Zwei Wege:

1. Unter **Konfiguration → Einstellungen → Plugins → Lister-Plugins** das
   Plugin entfernen und neu hinzufügen. Beim Hinzufügen fragt TC die Liste neu
   ab.
2. Oder bei geschlossenem TC in der `wincmd.ini` die `_detect`-Zeile des
   Plugins ersetzen (hier als Nummer 3):

   ```ini
   3_detect="MULTIMEDIA & (EXT="WEBP" | EXT="PNG" | EXT="JPG" | EXT="JPEG" | EXT="JPE" | EXT="JFIF" | EXT="GIF" | EXT="JP2" | EXT="J2K" | EXT="J2C" | EXT="JPC" | EXT="JPF" | EXT="JPX" | EXT="BNR")"
   ```

   Vorher eine Sicherung der `wincmd.ini` anlegen, danach TC starten.

Voraussetzung: Windows 10 oder 11.

## Einstellungen

Im Abschnitt `[WebpTC]` der `lsplugin.ini` von Total Commander:

| Schlüssel | Bedeutung |
|---|---|
| `Language=auto` / `de` / `en` | Sprache; `auto` (Standard) folgt Total Commander |
| `ConvertFormat=jpg` / `png` / `jp2` / `gif` | Zuletzt gewähltes Format beim Umwandeln (setzt das Plugin selbst) |
| `JpegQuality=85` | Zuletzt gewählte JPG-Qualität 1–100 (setzt das Plugin selbst) |
| `Jp2Quality=85` | Zuletzt gewählte JPEG-2000-Qualität 1–100, 100 = verlustfrei (setzt das Plugin selbst) |
| `Log=1` | Diagnose-Log nach `%TEMP%\webptc.log` (Laden, Bildgröße, Grafik, Umwandeln) |

## Bauen

Benötigt Visual Studio 2022/2026 (MSVC), CMake 3.28+ und beim ersten Build
Internet: CMake lädt libwebp 1.6.0 und OpenJPEG 2.5.4 (Prüfsummen festgelegt).

```powershell
.\build.ps1                 # x64 + x86, Release, inkl. Tests
.\build.ps1 -Arch x64       # nur 64 Bit
.\build.ps1 -Zip            # zusätzlich webptc.zip zur Installation
```

Ausgabe in `dist\`:

| Datei | Architektur |
|---|---|
| `dist\webptc.wlx64` | 64 Bit |
| `dist\webptc.wlx` | 32 Bit |
| `dist\licenses\` | Lizenztexte von libwebp und OpenJPEG |

`-Zip` packt zusätzlich `pluginst.inf` und beide READMEs dazu.

### Tests

- `build64\bin\webptest.exe` – Tests für Dekoder (WebP mit Alpha,
  verlustbehaftet, Animation mit Frame-Zeiten und Wiederholungen; PNG, JPG,
  GIF-Animationen, JPEG 2000 als JP2 und Codestream; GameCube-Banner mit
  Kachelreihenfolge, beiden RGB5A3-Pixelarten, BNR1 und BNR2; Erkennung am
  Inhalt; abgeschnittene Dateien), EXIF-Ausrichtung (alle acht Fälle), GIF-Leinwand
  (Versatz, Transparenz, Entsorgung 1/2/3), Verkleinern für die Anzeige,
  Zoom-Mathematik (Einpassen, Zoomstufen, fester Ankerpunkt, Verschieben,
  Größenänderung), Blättern im Ordner (Reihenfolge, nur Bilder, versteckte
  Dateien, ringsherum) und Umwandeln (PNG und verlustfreies JPEG 2000 pixelgenau
  mit allen Alpha-Stufen, JPG und JPEG 2000 werden mit sinkender Qualität
  kleiner, Weiß unter Transparenz, GIF mit Transparenz, Bildzeiten und
  Wiederholungen, Schreiben mit Ersetzen). Läuft bei `build.ps1` automatisch
  mit. `webptest.exe --sizes bild.webp [ordner]` listet Dateigrößen, Qualität
  in dB und Zeiten je Format und Qualitätsstufe; `webptest.exe --dump bild
  ordner` legt jeden Frame so, wie das Plugin ihn dekodiert, als PNG ab (zum
  Vergleich mit anderen Programmen).
- `tests\make_testdata.py` – erzeugt Testbilder in `testdata\` (braucht Pillow),
  mit farbigen Eckmarken, um in Screenshots zu prüfen, ob das ganze Bild
  sichtbar ist: WebP, PNG, JPG mit EXIF-Ausrichtung, Panorama über 16384
  Pixel, JPEG 2000, GIF mit Teilbildern und abgeschnittene Dateien.
- `harness\run.ps1` – lädt das Plugin wie Total Commander, ohne TC, und spielt
  Tasten, Mausrad, Ziehen, Klicks und Screenshots ab:

```powershell
.\harness\run.ps1 -File .\testdata\quer_4000x2500.webp -Actions @(
    "--at 500 shot {out}\fit.png", "--at 600 wheel 300,300,240",
    "--at 800 drag 500,400,300,250", "--at 1000 shot {out}\zoom.png", "--at 1200 exit")
```

`-Flags 128` = `lcp_darkmode`. Die Farben kommen wie im echten TC aus der
`wincmd.ini`, auf die `COMMANDER_INI` zeigt. Das Fenster heißt wie der Lister
`Lister - [datei]`; die Aktion `title` schreibt den Titel ins Log (zum Prüfen
des Blätterns mit `key 0x27` / `key 0x25`). Screenshots beim Blättern in einen
anderen Ordner legen (`-Out`), sonst werden sie mitgeblättert.

Den Umwandeln-Dialog bedienen die Aktionen `postkey A+0x53` (Alt+S über die
Nachrichtenschleife), `cinfo`, `cshot`, `ctext`, `cclick`, `cresize`,
`cwheel`, `cdblclick` und `answer` (auch für den Speichern-Dialog von
Windows); Liste in `harness.cpp`. Zum Speichern einen Ausgabeordner außerhalb von `%TEMP%`
nehmen (`-Out`), sonst öffnet „Speichern unter“ den zuletzt benutzten Ordner.

## Lizenz

Copyright (c) 2026 LordDog

Open source — feel free to use, modify, and distribute. Credits are appreciated but not required.

libwebp: BSD-3-Clause, OpenJPEG: BSD-2-Clause, siehe
[THIRD-PARTY-NOTICES.md](THIRD-PARTY-NOTICES.md).
