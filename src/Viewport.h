/**
 * WebpTC — Total Commander WLX plugin for viewing WebP images.
 *
 * Copyright (c) 2026 LordDog
 * Open source — feel free to use, modify, and distribute.
 * Credits are appreciated but not required.
 *
 * Zoom und Verschiebung, ohne UI. Koordinaten in Pixeln: Bild (0,0) ist die
 * linke obere Ecke des Bildes, Ansicht (0,0) die des Fensters.
 *
 * Regeln:
 *  - Einpassen: große Bilder so verkleinern, dass sie ganz sichtbar sind;
 *    kleine bleiben bei 100 % (werden nicht hochskaliert).
 *  - Solange eingepasst ist, passt jede Größenänderung des Fensters neu ein.
 *  - Zoomen hält den Bildpunkt unter dem Ankerpunkt fest.
 *  - Ist das Bild in einer Richtung kleiner als das Fenster, steht es dort
 *    mittig; sonst lässt es sich nur so weit verschieben, dass kein leerer
 *    Rand entsteht.
 */
#pragma once

class Viewport {
public:
    static constexpr double kMinScale = 0.01;   // 1 %
    static constexpr double kMaxScale = 32.0;   // 3200 %

    // Neues Bild: setzt auf Einpassen zurück.
    void SetImage(int width, int height);
    // Neue Fenstergröße. Eingepasst: neu einpassen. Sonst bleibt der Bildpunkt
    // in der Fenstermitte in der Mitte.
    void SetView(int width, int height);

    void   Fit();
    bool   IsFit() const { return m_fit; }
    // Maßstab beim Einpassen (höchstens 1)
    double FitScale() const;

    double Scale() const { return m_scale; }
    // Position der linken oberen Bildecke in der Ansicht
    double OffsetX() const { return m_offX; }
    double OffsetY() const { return m_offY; }

    // Auf Maßstab scale zoomen, (ax, ay) in Ansichtskoordinaten bleibt fest.
    void ZoomTo(double scale, double ax, double ay);
    // steps Zoomstufen vor (> 0) bzw. zurück (< 0), Anker wie bei ZoomTo.
    void ZoomStep(int steps, double ax, double ay);
    void ZoomStepCentered(int steps) { ZoomStep(steps, m_viewW / 2.0, m_viewH / 2.0); }
    // Nächste Zoomstufe ausgehend von current; die Einpass-Größe ist auch eine Stufe.
    double NextScale(double current, int direction) const;

    void PanBy(double dx, double dy);
    // Bild größer als das Fenster (in mindestens einer Richtung)?
    bool CanPan() const;

    int ImageWidth() const { return m_imgW; }
    int ImageHeight() const { return m_imgH; }
    int ViewWidth() const { return m_viewW; }
    int ViewHeight() const { return m_viewH; }

    // Umrechnung Ansicht -> Bild
    double ViewToImageX(double x) const { return (x - m_offX) / m_scale; }
    double ViewToImageY(double y) const { return (y - m_offY) / m_scale; }

private:
    void ClampOffsets();

    int    m_imgW = 0, m_imgH = 0;
    int    m_viewW = 0, m_viewH = 0;
    double m_scale = 1.0;
    double m_offX = 0.0, m_offY = 0.0;
    bool   m_fit = true;
};
