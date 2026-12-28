#pragma once
#include <QColor>
#include <QImage>
#include <QPoint>
#include <QWidget>

namespace Glow {
QImage render(int width, int height, int size, bool glowMode, const QColor &color, const QPoint &shift);
}

class GlowWindow : public QWidget
{
public:
    GlowWindow();
    void present(const QImage &image, const QPoint &pos);
protected:
    void paintEvent(QPaintEvent *e) override;
private:
    QImage m_image;
};
