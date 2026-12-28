#include "zoomlayer.h"
#include "store.h"
#include "theme.h"

#include <QMouseEvent>
#include <QPainter>
#include <QRegion>

ZoomLayer::ZoomLayer()
    : QWidget(nullptr, Qt::Tool | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint | Qt::WindowDoesNotAcceptFocus |
                           Qt::NoDropShadowWindowHint)
{
    setAttribute(Qt::WA_TranslucentBackground);
    setAttribute(Qt::WA_ShowWithoutActivating);
    setMouseTracking(true);
}

void ZoomLayer::present(const QRect &area, const QList<Tile> &tiles, bool hasLabel, const QRect &label,
                        const QString &text, const QFont &font)
{
    m_tiles = tiles;
    m_hasLabel = hasLabel;
    m_label = label;
    m_text = text;
    m_font = font;
    if (geometry() != area) setGeometry(area);
    QRegion mask;
    for (const Tile &t : tiles) mask = mask.united(QRegion(t.rect.translated(-area.topLeft())));
    if (hasLabel) mask = mask.united(QRegion(label.translated(-area.topLeft())));
    setMask(mask);
    if (!isVisible()) show();
    raise();
    update();
}

int ZoomLayer::indexAt(const QPoint &global) const
{
    int best = -1, bestW = -1;
    for (const Tile &t : m_tiles)
        if (t.rect.contains(global) && t.rect.width() > bestW) { best = t.index; bestW = t.rect.width(); }
    return best;
}

bool ZoomLayer::containsPointer(const QPoint &global) const
{
    return indexAt(global) >= 0;
}

void ZoomLayer::mouseReleaseEvent(QMouseEvent *e)
{
    const int i = indexAt(e->globalPosition().toPoint());
    if (i >= 0 && onClick) onClick(i, e->button());
}

void ZoomLayer::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
    const QPoint origin = geometry().topLeft();
    for (const Tile &t : m_tiles)
        p.drawPixmap(t.rect.translated(-origin), t.pix);
    if (m_hasLabel) {
        const QRect r = m_label.translated(-origin);
        p.setPen(QPen(Theme::Border, 1));
        QColor bg = Theme::PopupBg;
        bg.setAlpha(240);
        p.setBrush(bg);
        p.drawRoundedRect(QRectF(r).adjusted(0.5, 0.5, -0.5, -0.5), r.height() / 3.0, r.height() / 3.0);
        p.setPen(Theme::Text);
        p.setFont(m_font);
        p.drawText(r, Qt::AlignCenter, m_text);
    }
}
