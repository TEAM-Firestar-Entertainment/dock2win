#include "glow.h"

#include <QPainter>
#include <QtMath>
#include <vector>

namespace {

void boxBlur(std::vector<float> &a, int w, int h, int radius)
{
    if (radius < 1) return;
    std::vector<float> tmp(a.size());
    const float inv = 1.0f / float(2 * radius + 1);
    for (int pass = 0; pass < 2; ++pass) {
        const bool horizontal = pass == 0;
        const int lines = horizontal ? h : w, len = horizontal ? w : h;
        for (int l = 0; l < lines; ++l) {
            auto at = [&](int i) -> float & { return horizontal ? tmp[l * w + i] : tmp[i * w + l]; };
            auto src = [&](int i) -> float { i = qBound(0, i, len - 1); return horizontal ? a[l * w + i] : a[i * w + l]; };
            float sum = 0;
            for (int i = -radius; i <= radius; ++i) sum += src(i);
            for (int i = 0; i < len; ++i) {
                at(i) = sum * inv;
                sum += src(i + radius + 1) - src(i - radius);
            }
        }
        a.swap(tmp);
    }
}

}

namespace Glow {

QImage render(int width, int height, int size, bool glowMode, const QColor &color, const QPoint &shift)
{
    const int w = width + 2 * size, h = height + 2 * size;
    auto outline = [&](int ox, int oy, int grow) {
        std::vector<float> m(size_t(w) * h, 0.0f);
        for (int y = qMax(0, size + oy - grow); y < qMin(h, size + height + oy + grow); ++y)
            for (int x = qMax(0, size + ox - grow); x < qMin(w, size + width + ox + grow); ++x)
                m[size_t(y) * w + x] = 255.0f;
        return m;
    };
    const int grow = glowMode ? int(size * 0.25) : 0;
    std::vector<float> blurred = outline(shift.x(), shift.y(), grow);
    const double sigma = qMax(1.0, size / 3.2);
    const int radius = qMax(1, int(sigma * 0.8 + 0.5));
    for (int i = 0; i < 3; ++i) boxBlur(blurred, w, h, radius);
    const std::vector<float> inner = outline(0, 0, 0);
    const double peak = glowMode ? 0.95 : 0.55;

    QImage img(w, h, QImage::Format_ARGB32_Premultiplied);
    for (int y = 0; y < h; ++y) {
        auto *line = reinterpret_cast<QRgb *>(img.scanLine(y));
        for (int x = 0; x < w; ++x) {
            const size_t i = size_t(y) * w + x;
            double a = qPow(qBound(0.0f, blurred[i], 255.0f) / 255.0, 0.8) * 255.0 * peak;
            a = qBound(0.0, a - inner[i], 255.0);
            const int ai = int(a);
            line[x] = qPremultiply(qRgba(color.red(), color.green(), color.blue(), ai));
        }
    }
    return img;
}

}

GlowWindow::GlowWindow()
    : QWidget(nullptr, Qt::Tool | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint | Qt::WindowTransparentForInput |
                           Qt::WindowDoesNotAcceptFocus | Qt::NoDropShadowWindowHint)
{
    setAttribute(Qt::WA_TranslucentBackground);
    setAttribute(Qt::WA_ShowWithoutActivating);
}

void GlowWindow::present(const QImage &image, const QPoint &pos)
{
    m_image = image;
    setGeometry(QRect(pos, image.size()));
    if (!isVisible()) show();
    update();
}

void GlowWindow::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setCompositionMode(QPainter::CompositionMode_Source);
    p.drawImage(0, 0, m_image);
}
