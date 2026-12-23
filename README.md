# WebpTC

Total Commander lister plugin (WLX) for viewing images: WebP, PNG, JPG, GIF,
JPEG 2000 and GameCube banners (`.bnr`).

- [Deutsch](README.de.md)
- [English](README.en.md)

## Overview

**WebpTC** shows images in Total Commander's lister (F3) and in Quick View
(Ctrl+Q). It is native C++ with statically linked libwebp and OpenJPEG; PNG,
JPG and GIF go through the Windows Imaging Component. Rendered with Direct2D,
for 32 and 64 bit.

- WebP, PNG, JPG, GIF and JPEG 2000, recognized by content, not by extension
- GameCube banners (`opening.bnr`): view the 96 × 32 banner image and save it
  as PNG (or JPG, JPEG 2000, GIF) with Alt+S
- Fits large images to the window when opened (small ones stay at 100 %)
- Zoom with the mouse wheel (around the pointer) or **+ / −**; **0** fits again
- Drag with the mouse (or use the arrow keys) to move the zoomed image
- Arrow keys browse the images in the folder, wrapping around at the end
- Transparency on a checkerboard, animated WebP and GIF play
- JPG photos are rotated according to their EXIF orientation
- **Ctrl+C** copies the image; colors and dark mode follow Total Commander
- **Alt+S** converts to PNG, JPG, JPEG 2000 or GIF (animations become an
  animated GIF), with a quality slider for JPG and JPEG 2000 and a preview of
  the result with its file size
- English or German user interface, following Total Commander's language

See the full [Deutsch](README.de.md) / [English](README.en.md) docs for the
key reference, installation, settings and build instructions.
