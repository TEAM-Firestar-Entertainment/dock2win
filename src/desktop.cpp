#include "desktop.h"
#include "appsscreen.h"
#include "bars.h"
#include "flyouts.h"
#include "store.h"
#include "icons.h"
#include "metrics.h"

#include <QKeyEvent>
#include <QLayout>
#include <QLinearGradient>
#include <QPainter>
#include <QRadialGradient>

static constexpr int BAR_H = 60;

static Tile *demoButton(const QString &title)
{
    auto *t = new Tile(QIcon(Icons::discLetterIcon(title, S(22))), S(22), QSize(S(40), S(40)));
    return t;
}

static void demoTools(ToolsStrip *t)
{
    t->addCustomTile(demoButton("Screenshot"));
    t->setItems(TrayItems{true, true, true, true, true, true, true});
    t->setTray(3, 2, false, 82, true, true);
    t->setClock("14:32", "Tue 10 Nov");
    t->setBadge(3);
}

static void seedNotifications()
{
    static bool done = false;
    if (done) return;
    done = true;
    Store &st = Store::i();
    st.post("Calendar", "Standup in 10 minutes", "Daily sync \u00b7 Room 2");
    st.post("Mail", "New message from Jana", "Re: invoice for October \u2014 I attached the final version, please check the totals.");
    st.post("Security", "Updates are ready", "Restart your PC to finish installing 3 updates.");
}

Desktop::Desktop(QWidget *parent) : QWidget(parent)
{
    setFocusPolicy(Qt::StrongFocus);
    resize(1600, 900);
}

QStringList Desktop::sceneNames()
{
    return {"single", "dual", "tray", "apps", "notifications", "context", "grid"};
}

void Desktop::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    QLinearGradient bg(0, 0, width(), height());
    bg.setColorAt(0.0, QColor("#1b1038"));
    bg.setColorAt(0.5, QColor("#10224a"));
    bg.setColorAt(1.0, QColor("#0a3a4a"));
    p.fillRect(rect(), bg);

    auto blob = [&](QPointF c, qreal r, QColor col) {
        QRadialGradient g(c, r);
        col.setAlpha(150);
        g.setColorAt(0, col);
        col.setAlpha(0);
        g.setColorAt(1, col);
        p.fillRect(rect(), g);
    };
    blob({width() * .22, height() * .30}, 520, QColor("#8a5cff"));
    blob({width() * .78, height() * .72}, 620, QColor("#19c6c0"));
    blob({width() * .62, height() * .16}, 420, QColor("#ff6aa6"));
}

void Desktop::keyPressEvent(QKeyEvent *e)
{
    const int i = e->key() - Qt::Key_1;
    const QStringList names = sceneNames();
    if (i >= 0 && i < names.size())
        showScene(names[i]);
    else
        QWidget::keyPressEvent(e);
}

template <class T> T *Desktop::add(T *w)
{
    w->setParent(this);
    w->show();
    m_scene << w;
    return w;
}

void Desktop::refit()
{
    for (const Placement &p : std::as_const(m_placements))
        placeAbove(p.w, p.anchor, p.align, p.gap);
}

void Desktop::clearScene()
{
    m_placements.clear();
    qDeleteAll(m_scene);
    m_scene.clear();
}

void Desktop::placeAbove(QWidget *w, QWidget *anchor, Qt::Alignment align, int gap)
{
    if (!m_placements.isEmpty() || true) {
        bool known = false;
        for (const Placement &p : std::as_const(m_placements)) known |= (p.w == w);
        if (!known) m_placements.append({w, anchor, align, gap});
    }
    w->adjustSize();
    const QPoint tl = anchor->mapTo(this, QPoint(0, 0));
    int x = tl.x();
    if (align & Qt::AlignRight)        x = tl.x() + anchor->width() - w->width();
    else if (align & Qt::AlignHCenter) x = tl.x() + (anchor->width() - w->width()) / 2;
    x = qBound(10, x, width() - w->width() - 10);
    w->move(x, tl.y() - gap - w->height());
}

void Desktop::placeBelow(QWidget *w, QWidget *anchor, Qt::Alignment align, int gap)
{
    w->adjustSize();
    const QPoint tl = anchor->mapTo(this, QPoint(0, 0));
    int x = tl.x();
    if (align & Qt::AlignRight)        x = tl.x() + anchor->width() - w->width();
    else if (align & Qt::AlignHCenter) x = tl.x() + (anchor->width() - w->width()) / 2;
    x = qBound(10, x, width() - w->width() - 10);
    w->move(x, tl.y() + anchor->height() + gap);
}

void Desktop::showScene(const QString &name)
{
    clearScene();

    if (name == "grid") {
        auto *s = add(new AppsScreen(size()));
        s->setGeometry(rect());
        return;
    }

    if (name == "dual") {
        auto *dock = add(new Dock);
        dock->items->setEntries(demoEntries());
        dock->addLeftTile(demoButton("Calculator"));
        dock->adjustSize();
        dock->move((width() - dock->width()) / 2, height() - dock->height() - 8);
        dock->items->tiles[1]->setHot(true);

        auto *pill = add(new ToolsPill);
        demoTools(pill->tools);
        pill->layout()->activate();
        pill->adjustSize();
        pill->move(width() - pill->width() - 8, 8);

        auto *tip = add(new Tip("Browser"));
        placeAbove(tip, dock->items->tiles[1], Qt::AlignHCenter, 14);
        return;
    }

    seedNotifications();
    auto *bar = add(new SingleBar);
    bar->items->setEntries(demoEntries());
    demoTools(bar->tools);
    bar->addLeftTile(demoButton("Calculator"));
    bar->setGeometry(0, height() - BAR_H, width(), BAR_H);
    bar->relayout();

    if (name == "single") {
        bar->items->tiles[1]->setHot(true);
        auto *tip = add(new Tip("Browser"));
        placeAbove(tip, bar->items->tiles[1], Qt::AlignHCenter, 8);
    } else if (name == "tray") {
        bar->tools->tray->setHot(true);
        auto *f = add(new TrayFlyout);
        placeAbove(f, bar->tools->tray, Qt::AlignRight, 12);
    } else if (name == "apps") {
        bar->grid->setHot(true);
        auto *f = add(new AppsFlyout);
        placeAbove(f, bar->grid, Qt::AlignLeft, 12);
    } else if (name == "notifications") {
        bar->tools->bell->setHot(true);
        auto *f = add(new NotificationFlyout);
        placeAbove(f, bar->tools->bell, Qt::AlignRight, 12);
    } else if (name == "context") {
        auto *t = bar->items->tiles[3];
        t->setHot(true);
        auto *f = add(new ContextFlyout("Code", true, 3, true));
        placeAbove(f, t, Qt::AlignHCenter, 12);
    }
}
