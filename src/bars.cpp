#include "bars.h"
#include "metrics.h"
#include "theme.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QtMath>
#include <QVBoxLayout>

QList<BarEntry> demoEntries()
{
    using namespace Icons;
    struct D { const char *n; AppKind k; const char *s; };
    const D defs[] = {{"Files", Files, "open"}, {"Browser", Browser, "open"}, {"Terminal", Terminal, "minimized"},
                      {"Code", Code, "open"}, {"Music", Music, "minimized"}, {"Chat", Chat, ""},
                      {"Photos", Photos, ""}, {"Notes", Notes, ""}, {"Mail", Mail, ""}};
    QList<BarEntry> out;
    for (const D &d : defs)
        out << BarEntry{d.n, appIcon(d.k, 28), d.s};
    return out;
}

Tile *makeGridTile(QWidget *parent)
{
    auto *t = new Tile(Icons::icon(Icons::Grid, S(20), Theme::Text), S(20), QSize(S(46), S(46)), parent);
    t->setProperty("kind", "dock");
    return t;
}

AppItems::AppItems(Qt::Orientation o, QWidget *parent) : QWidget(parent)
{
    const bool v = o == Qt::Vertical;
    auto *h = new QBoxLayout(v ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight, this);
    if (v) h->setContentsMargins(0, S(3), 0, S(3));
    else h->setContentsMargins(S(3), 0, S(3), 0);
    h->setSpacing(S(6));
}

void AppItems::setEntries(const QList<BarEntry> &entries)
{
    auto *h = static_cast<QBoxLayout *>(layout());
    clearLayout(h);
    tiles.clear();
    for (int i = 0; i < entries.size(); ++i) {
        const BarEntry &e = entries[i];
        auto *t = new DockTile(QIcon(e.icon), S(28), QSize(S(46), S(46)));
        t->setState(e.state);
        connect(t, &QToolButton::clicked, this, [this, i]() { emit entryClicked(i); });
        connect(t, &Tile::rightClicked, this, [this, i]() { emit entryRightClicked(i); });
        connect(t, &Tile::hoverChanged, this, [this, i](bool in) { emit entryHovered(i, in); });
        tiles << t;
        h->addWidget(t);
        t->show();
    }
    layout()->activate();
    resize(sizeHint());
    setVisible(!entries.isEmpty());
    emit sizeChanged();
}

void AppItems::setStates(const QStringList &states)
{
    for (int i = 0; i < tiles.size() && i < states.size(); ++i)
        tiles[i]->setState(states[i]);
}

ToolsStrip::ToolsStrip(Qt::Orientation o, QWidget *parent) : QWidget(parent), m_o(o)
{
    const bool vert = o == Qt::Vertical;
    auto *h = new QBoxLayout(vert ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight, this);
    h->setContentsMargins(0, 0, 0, 0);
    h->setSpacing(S(4));

    const QSize sq(S(40), S(40));
    gear   = new Tile(Icons::icon(Icons::Gear, S(20), Theme::Text), S(20), sq);
    extras = new Tile(Icons::icon(Icons::Tune, S(20), Theme::Text), S(20), sq);

    const QPixmap strip = Icons::trayStrip(S(20), S(14), Theme::Text);
    const int span = 3 * S(20) + 2 * S(14);
    tray = new Tile(QIcon(strip), S(20), vert ? QSize(S(40), span + S(28)) : QSize(span + S(28), S(40)));
    tray->setIconSize(vert ? QSize(S(20), span) : QSize(span, S(20)));

    auto *clock = new QWidget;
    m_clock = clock;
    auto *cv = new QVBoxLayout(clock);
    cv->setContentsMargins(vert ? S(2) : S(8), 0, vert ? S(2) : S(8), 0);
    cv->setSpacing(0);
    time = makeLabel("14:32", "ClockTime", Qt::AlignHCenter);
    date = makeLabel("10.11.2026", "ClockDate", Qt::AlignHCenter);
    cv->addWidget(time);
    cv->addWidget(date);

    bell    = new Tile(Icons::icon(Icons::Bell, S(20), Theme::Text, 1), S(20), sq);
    chevron = new Tile(Icons::icon(Icons::Chevron, S(18), Theme::Text, 0), S(18), sq);

    for (QWidget *w : {static_cast<QWidget *>(gear), static_cast<QWidget *>(extras),
                       static_cast<QWidget *>(tray), clock, static_cast<QWidget *>(bell),
                       static_cast<QWidget *>(chevron)})
        h->addWidget(w, 0, Qt::AlignCenter);
}

void ToolsStrip::setChevron(int dir)
{
    m_chevDir = dir;
    chevron->setIcon(Icons::icon(Icons::Chevron, S(18), Theme::Text, dir));
}

void ToolsStrip::setClock(const QString &t, const QString &d)
{
    time->setText(t);
    date->setText(d);
    date->setVisible(!d.isEmpty());
}

void ToolsStrip::addCustomTile(Tile *t)
{
    static_cast<QBoxLayout *>(layout())->insertWidget(m_custom++, t, 0, Qt::AlignCenter);
    t->show();
}

void ToolsStrip::setItems(const TrayItems &it)
{
    m_items = it;
    m_clock->setVisible(it.clock);
    extras->setVisible(it.extras);
    bell->setVisible(it.bell);
    chevron->setVisible(it.arrow);
    layout()->activate();
}

void ToolsStrip::setTray(int wifiBars, int volumeLevel, bool muted, int battery, bool charging, bool hasBattery)
{
    const int px = S(20), gap = S(14);
    const bool wifi = m_items.wifi, sound = m_items.sound, batt = m_items.battery && hasBattery;
    const int n = int(wifi) + int(sound) + int(batt);
    tray->setVisible(n > 0);
    if (n == 0)
        return;
    const int w = n * px + (n - 1) * gap;
    const bool vert = m_o == Qt::Vertical;
    tray->setFixedSize(vert ? QSize(S(40), w + S(28)) : QSize(w + S(28), S(40)));
    tray->setIconSize(vert ? QSize(px, w) : QSize(w, px));

    const QPixmap ref = Icons::pixmap(Icons::Wifi, px, Theme::Text, 3);
    const double dpr = ref.devicePixelRatio();
    QPixmap pm(qCeil((vert ? px : w) * dpr), qCeil((vert ? w : px) * dpr));
    pm.setDevicePixelRatio(dpr);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
    int pos = 0;
    auto put = [&](const QPixmap &icon) {
        p.drawPixmap(vert ? 0 : pos, vert ? pos : 0, icon);
        pos += px + gap;
    };
    if (wifi) put(Icons::pixmap(Icons::Wifi, px, Theme::Text, wifiBars));
    if (sound) put(Icons::pixmap(Icons::Speaker, px, Theme::Text, volumeLevel, muted));
    if (batt) put(Icons::pixmap(Icons::Battery, px, Theme::Text, battery, charging));
    p.end();
    tray->setIcon(QIcon(pm));
}

void ToolsStrip::setBadge(int unread)
{
    bell->setIcon(Icons::icon(Icons::Bell, S(20), Theme::Text, unread > 0 ? 1 : 0));
}

SingleBar::SingleBar(Qt::Orientation o, QWidget *parent) : QFrame(parent), m_o(o)
{
    setObjectName("SingleBar");
    grid  = makeGridTile(this);
    m_leftHost = new QWidget(this);
    auto *lh = new QBoxLayout(o == Qt::Vertical ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight, m_leftHost);
    lh->setContentsMargins(0, 0, 0, 0);
    lh->setSpacing(S(4));
    items = new AppItems(o, this);
    tools = new ToolsStrip(o, this);
    items->resize(items->sizeHint());
    tools->resize(tools->sizeHint());
    connect(items, &AppItems::sizeChanged, this, [this]() {
        items->resize(items->sizeHint());
        relayout();
    });
}

void SingleBar::resizeEvent(QResizeEvent *e)
{
    QFrame::resizeEvent(e);
    relayout();
}

void SingleBar::addLeftTile(Tile *t)
{
    m_leftHost->layout()->addWidget(t);
    t->show();
    relayout();
}

int SingleBar::edgeReserve() const
{
    const bool v = m_o == Qt::Vertical;
    const int start = (v ? grid->height() : grid->width()) +
                      (m_leftHost->layout()->isEmpty() ? 0 : S(4) + (v ? m_leftHost->height() : m_leftHost->width()));
    const int end = v ? tools->height() : tools->width();
    return S(16) + qMax(start, end) + S(10);
}

void SingleBar::relayout()
{
    m_leftHost->layout()->activate();
    m_leftHost->resize(m_leftHost->sizeHint());
    tools->resize(tools->sizeHint());
    const int w = width(), h = height(), m = S(16);
    if (m_o == Qt::Vertical) {
        grid->move((w - grid->width()) / 2, m);
        tools->move((w - tools->width()) / 2, h - m - tools->height());
        const bool hasLeftV = !m_leftHost->layout()->isEmpty();
        m_leftHost->setVisible(hasLeftV);
        m_leftHost->move((w - m_leftHost->width()) / 2, m + grid->height() + S(4));
        const int topEdge = m + grid->height() + (hasLeftV ? S(4) + m_leftHost->height() : 0);
        const int y = m_alignLeft ? topEdge + S(10) : qMax((h - items->height()) / 2, topEdge + S(10));
        items->move((w - items->width()) / 2, y);
        return;
    }
    grid->move(m, (h - grid->height()) / 2);
    tools->move(w - m - tools->width(), (h - tools->height()) / 2);
    const bool hasLeft = !m_leftHost->layout()->isEmpty();
    m_leftHost->setVisible(hasLeft);
    m_leftHost->move(m + grid->width() + S(4), (h - m_leftHost->height()) / 2);
    const int leftEdge = m + grid->width() + (hasLeft ? S(4) + m_leftHost->width() : 0);
    const int x = m_alignLeft ? leftEdge + S(10) : qMax((w - items->width()) / 2, leftEdge + S(10));
    items->move(x, (h - items->height()) / 2);
}

void PillFrame::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const QRectF r = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
    const qreal half = qMin(r.width(), r.height()) / 2.0;
    const qreal radius = property("round").toBool() ? half : qMin<qreal>(half, S(qMax(6, Theme::Radius)));
    p.setPen(QPen(Theme::Border, 1));
    p.setBrush(Theme::BarFill);
    p.drawRoundedRect(r, radius, radius);
}

void Dock::fitMargins()
{
    const bool lone = items->tiles.isEmpty() && m_left == 0;
    const int across = S(6), along = lone ? S(6) : S(10);
    if (m_o == Qt::Vertical) layout()->setContentsMargins(across, along, across, along);
    else layout()->setContentsMargins(along, across, along, across);
}

void Dock::addLeftTile(Tile *t)
{
    static_cast<QBoxLayout *>(layout())->insertWidget(1 + m_left++, t);
    t->show();
    fitMargins();
}

Dock::Dock(Qt::Orientation o, QWidget *parent) : PillFrame(parent), m_o(o)
{
    setObjectName("Dock");
    setProperty("round", true);
    const bool vert = o == Qt::Vertical;
    auto *h = new QBoxLayout(vert ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight, this);
    h->setSpacing(S(6));
    grid = makeGridTile(this);
    grid->setIcon(Icons::icon(Icons::Dots, S(20), Theme::Text));
    h->addWidget(grid);
    sep = new QFrame;
    sep->setObjectName("VDivider");
    sep->setFixedSize(vert ? S(24) : 1, vert ? 1 : S(24));
    sep->hide();
    h->addWidget(sep);
    items = new AppItems(o);
    h->addWidget(items);
    items->hide();
    fitMargins();
    connect(items, &AppItems::sizeChanged, this, [this]() {
        sep->setVisible(!items->tiles.isEmpty());
        fitMargins();
        layout()->activate();
        adjustSize();
    });
}

ToolsPill::ToolsPill(Qt::Orientation o, QWidget *parent) : PillFrame(parent)
{
    setObjectName("ToolsPill");
    setProperty("round", true);
    const bool vert = o == Qt::Vertical;
    auto *h = new QBoxLayout(vert ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight, this);
    if (vert) h->setContentsMargins(S(9), S(10), S(9), S(10));
    else h->setContentsMargins(S(10), S(9), S(10), S(9));
    tools = new ToolsStrip(o);
    h->addWidget(tools);
}
