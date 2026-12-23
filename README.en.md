# WebpTC

A [Total Commander](https://www.ghisler.com/) lister plugin (WLX) for viewing
images – **WebP, PNG, JPG, GIF, JPEG 2000 and GameCube banners** – with F3 or
in Quick View (Ctrl+Q).

Native C++ with statically linked [libwebp](https://chromium.googlesource.com/webm/libwebp)
and [OpenJPEG](https://www.openjpeg.org/); PNG, JPG and GIF are read and
written by the Windows Imaging Component (WIC), GameCube banners are read by a
small decoder of its own. Rendered with Direct2D. No
dependencies besides the Windows system libraries, for 32 and 64 bit.

- [Deutsche Version](README.de.md)

> **Status:** version 0.3

## Features

- **Formats:** WebP, PNG, JPG, GIF and JPEG 2000 (`.jp2`, also raw codestreams
  `.j2k`). The format is recognized by content, not by extension: a PNG file
  named `image.webp` still shows correctly.
- **GameCube banners** (`opening.bnr`, BNR1 and BNR2): the 96 × 32 banner
  image with its transparency. It opens at 100 %; enlarge it with **+** or the
  mouse wheel, from 400 % pixels are shown exactly. **Alt+S** saves it, e.g.
  as PNG. The plugin does not show the banner's texts (game name, maker). Wii
  banners are a different format and are not recognized.
- **Fits the window when opened:** large images are scaled down until they are
  fully visible. Small images stay at 100 % (no upscaling). As long as the
  image is fitted, it follows every resize of the window.
- **Zoom** with the mouse wheel (around the mouse pointer) or with **+ / −**
  (around the window center), in steps from 1 % to 3200 %. The fit size is a
  step of its own. The current zoom shows briefly at the bottom right.
- **Move** the zoomed image by dragging with the left mouse button or with the
  arrow keys. The image cannot be dragged past its edges.
- **Browse the folder** with the arrow keys while the whole image is visible:
  **→** / **↓** next, **←** / **↑** previous image. After the last image it
  continues with the first and vice versa; a short notice at the top left
  says so. Order as in Explorer (`image2` before `image10`). Files that are
  only named like an image and hidden files are skipped. The Lister title
  shows the new file. In Quick View TC browses itself via the file cursor;
  TC's **N** / **P** continue from the file the Lister was opened with.
- **Transparency** is shown on a subtle checkerboard.
- **Animated WebP and GIF files** play with the frame times and loop count of
  the file. GIF sub-frames are composed as in a browser (offset, transparency,
  disposal).
- **JPG photos** are rotated according to their EXIF orientation: portrait
  photos stand upright.
- **Truncated files** (e.g. incomplete downloads): the readable part is shown,
  with a short notice at the bottom right. Files that cannot be read at all
  show a message with the reason.
- **Ctrl+C** copies the image (with alpha) to the clipboard.
- **Alt+S** converts the image to PNG, JPG, JPEG 2000 or GIF, animations also
  to an animated GIF (see [Converting](#converting)).
- Colors and dark mode follow the Total Commander main window.
- English or German user interface, following Total Commander's language.

## Keyboard and mouse

| Input | Action |
|---|---|
| Mouse wheel | Zoom around the mouse pointer |
| **+** / **−** (also num pad) | Zoom in / out |
| **0** or **\*** (num pad) | Fit to window |
| **/** (num pad) | Actual size (100 %) |
| Double-click | Fitted → 100 % at the click, otherwise → fit |
| Drag with left button | Move the zoomed image |
| Arrow keys | Move the zoomed image |
| **→** / **↓** (whole image visible) | Next image in the folder (after the last: the first) |
| **←** / **↑** (whole image visible) | Previous image in the folder (before the first: the last) |
| **Ctrl+C** | Copy the image |
| **Alt+S** | Convert (PNG, JPG, JPEG 2000, GIF) |
| **F1** | Key overview |
| **N** / **P** | Next / previous file (Lister) |
| **Esc** | Close Lister |

Also passed on to Lister: **1**–**8** (view mode), **F3** / **F7** and
**Ctrl+F** / **Ctrl+P**.

## Converting

**Alt+S** opens the "Convert" dialog:

- **PNG:** lossless, pixels exactly as in the original, transparency is kept
  (semi-transparent areas too). Images without transparency are saved as
  24-bit PNG.
- **JPG:** quality 1–100 via slider or number. Transparent areas become white
  (JPG has no transparency).
- **JPEG 2000** (`.jp2`): quality 1–100, lossless at 100. Transparency is
  kept. For photos often much smaller than a JPG of the same quality, but not
  every program opens JPEG 2000.
- **GIF:** at most 256 colors per frame, gradients are dithered. A pixel is
  either fully transparent or opaque (threshold: 50 % opacity). Animated WebP
  and GIF files become animated GIFs with all frames, frame times and loop
  count. Every frame is stored in full, so for large, long animations the GIF
  is many times larger than a WebP file.
- **Preview** of the result: it shows exactly the file that will be saved,
  with its size. Mouse wheel zooms, double-click toggles 100 % and fit, drag
  to move. Changing format or quality keeps zoom and position, so details can
  be compared directly.
- Encoding runs in the background; the dialog stays responsive.
- **Save as …** suggests the source file's name with the new extension in the
  same folder, `name (2).jpg` etc. for the same format (the source file itself
  cannot be overwritten), and asks before overwriting other files. For images
  from archives (TC shows them from a temp folder) the dialog opens the last
  used folder instead.
- For animations PNG, JPG and JPEG 2000 save the frame currently shown (the
  dialog names it), GIF saves all frames.
- The plugin remembers format and quality (separately for JPG and JPEG 2000)
  for next time.

Keys in the dialog: **Alt+P** / **Alt+J** / **Alt+2** / **Alt+G** format,
**Alt+Q** quality, **Alt+S** or **Enter** save, **Esc** cancel. In the preview
(reachable with Tab) **+** / **−** / **0** zoom, arrow keys move.

Color profiles (ICC) and metadata (EXIF, XMP) of the source file are not
carried over; JPG photos are rotated according to EXIF first, so the result
is the right way up.

## Rendering

- Scaling down uses Direct2D's high-quality cubic filter (no shimmering on fine
  patterns), slight enlargement uses cubic. At exactly 100 % and from 400 %
  pixels are shown exactly.
- The image lives in graphics memory. The limit is almost always 16384 pixels
  per side. Larger images (panoramas, for instance) are shown reduced by an
  integer factor: complete, but slightly softer when zoomed in. Converting
  always uses the full resolution.
- Color profiles (ICC) are not applied. CMYK JPGs (print files) are converted
  to RGB directly, without a color profile.
- In the 32-bit version very large images may fail for lack of memory; the
  plugin then reports this instead of crashing.

## Language

The plugin follows Total Commander's language (**Configuration → Options →
Language**, `LanguageIni` in `wincmd.ini`): `WCMD_DEU.LNG` → German, anything
else → English. Set `Language=de` or `Language=en` to override (see
[Settings](#settings)).

## Installation

1. Open `webptc.zip` in Total Commander (Enter) – TC offers to install it via
   `pluginst.inf`.
2. Or add `webptc.wlx64` / `webptc.wlx` under **Configuration → Options →
   Plugins → Lister plugins**.

TC offers the plugin these extensions: `webp`, `png`, `jpg`, `jpeg`, `jpe`,
`jfif`, `gif`, `jp2`, `j2k`, `j2c`, `jpc`, `jpf`, `jpx`, `bnr`. The plugin
decides the format by content; if it matches none of the formats, TC uses
another viewer. Damaged files show a message with the reason. The keyword `MULTIMEDIA`
in front of the list gives the plugin priority over TC's internal image
viewer; without it TC shows PNG, JPG and GIF itself.

You can tell that the plugin shows an image by the zoom display at the bottom
right when turning the mouse wheel, and by **Alt+S** opening the "Convert"
dialog.

### Updating when new extensions were added

TC asks a plugin for its extension list only when it is first installed and
stores it in `wincmd.ini` (section `[ListerPlugins]`, entry `n_detect`,
n = the plugin's number). Replacing the DLL does not change it, and in a test
reinstalling `webptc.zip` did not renew it either. The plugin is then not
offered new extensions: with an installation that only knew WebP, TC keeps
opening PNG, JPG and GIF with its own viewer; with one that did not know
GameCube banners yet, TC does not open `.bnr` files with the plugin. Two ways
out:

1. Remove the plugin under **Configuration → Options → Plugins → Lister
   plugins** and add it again. When adding, TC asks for the list again.
2. Or, with TC closed, replace the plugin's `_detect` line in `wincmd.ini`
   (number 3 in this example):

   ```ini
   3_detect="MULTIMEDIA & (EXT="WEBP" | EXT="PNG" | EXT="JPG" | EXT="JPEG" | EXT="JPE" | EXT="JFIF" | EXT="GIF" | EXT="JP2" | EXT="J2K" | EXT="J2C" | EXT="JPC" | EXT="JPF" | EXT="JPX" | EXT="BNR")"
   ```

   Back up `wincmd.ini` first, then start TC.

Requires Windows 10 or 11.

## Settings

In the `[WebpTC]` section of Total Commander's `lsplugin.ini`:

| Key | Meaning |
|---|---|
| `Language=auto` / `de` / `en` | Language; `auto` (default) follows Total Commander |
| `ConvertFormat=jpg` / `png` / `jp2` / `gif` | Format last chosen for converting (set by the plugin) |
| `JpegQuality=85` | JPG quality 1–100 last chosen (set by the plugin) |
| `Jp2Quality=85` | JPEG 2000 quality 1–100 last chosen, 100 = lossless (set by the plugin) |
| `Log=1` | Diagnostic log to `%TEMP%\webptc.log` (loading, image size, graphics, converting) |

## Building

Requires Visual Studio 2022/2026 (MSVC), CMake 3.28+ and, for the first build,
internet access: CMake downloads libwebp 1.6.0 and OpenJPEG 2.5.4 (checksums
pinned).

```powershell
.\build.ps1                 # x64 + x86, Release, with tests
.\build.ps1 -Arch x64       # 64 bit only
.\build.ps1 -Zip            # also create webptc.zip for installation
```

Output in `dist\`:

| File | Architecture |
|---|---|
| `dist\webptc.wlx64` | 64 bit |
| `dist\webptc.wlx` | 32 bit |
| `dist\licenses\` | libwebp and OpenJPEG license texts |

`-Zip` also packs `pluginst.inf` and both READMEs.

### Tests

- `build64\bin\webptest.exe` – decoder tests (WebP with alpha, lossy,
  animation with frame times and loops; PNG, JPG, GIF animations, JPEG 2000 as
  JP2 and codestream; GameCube banners with tile order, both RGB5A3 pixel
  kinds, BNR1 and BNR2; recognition by content; truncated files), EXIF
  orientation (all eight cases), GIF canvas (offset, transparency, disposal
  1/2/3), downscaling for display, zoom math (fit, zoom steps, fixed anchor
  point, panning, resizing), folder browsing (order, images only, hidden
  files, wraparound) and converting (PNG and lossless JPEG 2000
  pixel-exact with all alpha levels, JPG and JPEG 2000 shrink with lower
  quality, white under transparency, GIF with transparency, frame times and
  loop count, write-and-replace). Runs automatically with `build.ps1`.
  `webptest.exe --sizes image.webp [folder]` lists file sizes, quality in dB
  and timings per format and quality level; `webptest.exe --dump image folder`
  writes every frame as the plugin decodes it to PNG (for comparison with
  other programs).
- `tests\make_testdata.py` – creates test images in `testdata\` (needs
  Pillow), with colored corner marks to check in screenshots that the whole
  image is visible: WebP, PNG, JPG with EXIF orientation, a panorama over
  16384 pixels, JPEG 2000, GIF with sub-frames and truncated files.
- `harness\run.ps1` – loads the plugin like Total Commander, without TC, and
  plays back keys, mouse wheel, dragging, clicks and screenshots:

```powershell
.\harness\run.ps1 -File .\testdata\quer_4000x2500.webp -Actions @(
    "--at 500 shot {out}\fit.png", "--at 600 wheel 300,300,240",
    "--at 800 drag 500,400,300,250", "--at 1000 shot {out}\zoom.png", "--at 1200 exit")
```

`-Flags 128` = `lcp_darkmode`. As in the real TC, the colors come from the
`wincmd.ini` that `COMMANDER_INI` points to. Like the Lister, the window is
titled `Lister - [file]`; the action `title` writes the title to the log (to
check browsing with `key 0x27` / `key 0x25`). When browsing, put screenshots
in another folder (`-Out`), otherwise they get browsed too.

The convert dialog is driven by the actions `postkey A+0x53` (Alt+S through
the message loop), `cinfo`, `cshot`, `ctext`, `cclick`, `cresize`, `cwheel`,
`cdblclick` and `answer` (also for the Windows save dialog); see
`harness.cpp`. To save, use an output folder outside `%TEMP%` (`-Out`),
otherwise "Save as" opens the last used folder.

## License

Copyright (c) 2026 LordDog

Open source — feel free to use, modify, and distribute. Credits are appreciated but not required.

libwebp: BSD-3-Clause, OpenJPEG: BSD-2-Clause, see
[THIRD-PARTY-NOTICES.md](THIRD-PARTY-NOTICES.md).
