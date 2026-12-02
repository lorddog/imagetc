/**
 * WebpTC — Total Commander WLX plugin for viewing WebP images.
 *
 * Copyright (c) 2026 LordDog
 * Open source — feel free to use, modify, and distribute.
 * Credits are appreciated but not required.
 */
#include "Viewport.h"
#include <algorithm>
#include <cmath>

namespace {

// Zoomstufen wie in üblichen Bildbetrachtern (Maßstab, 1 = 100 %)
constexpr double kLevels[] = {
    0.01, 0.02, 0.03, 0.05, 0.07, 0.10, 0.15, 0.20, 0.25, 1.0 / 3, 0.50, 2.0 / 3,
    1.0, 1.5, 2.0, 3.0, 4.0, 6.0, 8.0, 12.0, 16.0, 24.0, 32.0,
};

void ClampAxis(double& off, int img, int view, double scale)
{
    const double content = img * scale;
    if (content <= view) off = (view - content) / 2.0;
    else off = std::clamp(off, view - content, 0.0);
}

} // namespace

void Viewport::SetImage(int width, int height)
{
    m_imgW = std::max(width, 0);
    m_imgH = std::max(height, 0);
    Fit();
}

void Viewport::SetView(int width, int height)
{
    width = std::max(width, 0);
    height = std::max(height, 0);
    if (m_fit) {
        m_viewW = width;
        m_viewH = height;
        Fit();
        return;
    }
    const double cx = ViewToImageX(m_viewW / 2.0), cy = ViewToImageY(m_viewH / 2.0);
    m_viewW = width;
    m_viewH = height;
    m_offX = m_viewW / 2.0 - cx * m_scale;
    m_offY = m_viewH / 2.0 - cy * m_scale;
    ClampOffsets();
}

double Viewport::FitScale() const
{
    if (m_imgW <= 0 || m_imgH <= 0 || m_viewW <= 0 || m_viewH <= 0) return 1.0;
    const double s = std::min((double)m_viewW / m_imgW, (double)m_viewH / m_imgH);
    return std::min(s, 1.0);
}

void Viewport::Fit()
{
    m_fit = true;
    m_scale = FitScale();
    ClampOffsets();
}

void Viewport::ZoomTo(double scale, double ax, double ay)
{
    const double fit = FitScale();
    scale = std::clamp(scale, std::min(kMinScale, fit), kMaxScale);
    if (std::fabs(scale - fit) < 1e-9) {
        // Genau die Einpass-Größe: wieder einpassen (folgt dann dem Fenster).
        Fit();
        return;
    }
    const double ix = ViewToImageX(ax), iy = ViewToImageY(ay);
    m_scale = scale;
    m_offX = ax - ix * m_scale;
    m_offY = ay - iy * m_scale;
    m_fit = false;
    ClampOffsets();
}

double Viewport::NextScale(double current, int direction) const
{
    const double fit = FitScale();
    const double lo = std::min(kMinScale, fit);
    double best = current;
    bool found = false;
    auto consider = [&](double s) {
        if (s < lo || s > kMaxScale) return;
        if (direction > 0 && s > current * 1.001 && (!found || s < best)) { best = s; found = true; }
        if (direction < 0 && s < current * 0.999 && (!found || s > best)) { best = s; found = true; }
    };
    for (double s : kLevels) consider(s);
    consider(fit);
    if (!found && direction < 0 && current > lo) best = lo;
    return best;
}

void Viewport::ZoomStep(int steps, double ax, double ay)
{
    if (steps == 0) return;
    double s = m_scale;
    const int dir = steps > 0 ? 1 : -1;
    for (int i = 0; i != steps; i += dir) s = NextScale(s, dir);
    ZoomTo(s, ax, ay);
}

void Viewport::PanBy(double dx, double dy)
{
    m_offX += dx;
    m_offY += dy;
    ClampOffsets();
}

bool Viewport::CanPan() const
{
    return m_imgW * m_scale > m_viewW + 0.5 || m_imgH * m_scale > m_viewH + 0.5;
}

void Viewport::ClampOffsets()
{
    ClampAxis(m_offX, m_imgW, m_viewW, m_scale);
    ClampAxis(m_offY, m_imgH, m_viewH, m_scale);
}
