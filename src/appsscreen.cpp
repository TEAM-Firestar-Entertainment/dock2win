#include "appsscreen.h"
#include "icons.h"
#include "store.h"
#include "theme.h"
#include "widgets.h"

#include <QGridLayout>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPushButton>
#include <QVBoxLayout>
#include <QWheelEvent>

namespace {
constexpr int HEAD_H = 84, FOOT_H = 56, SIDE = 80, TILE_W = 132, TILE_H = 136, ICON = 56;
}

GridTile::GridTile(const QString &name, const QPixmap &icon, bool starred, bool hot, QWidget *parent)
    : QFrame(parent)
{
    setObjectName("GridTile");
    setFixedSize(TILE_W, TILE_H);
    setCursor(Qt::PointingHandCursor);
    if (hot) setProperty("hot", true);

    auto *v = new QVBoxLayout(this);
    v->setContentsMargins(6, 16, 6, 8);
    v->setSpacing(10);
    auto *img = new QLabel;
    img->setPixmap(icon);
    img->setFixedSize(ICON, ICON);
    img->setAttribute(Qt::WA_TransparentForMouseEvents);
    v->addWidget(img, 0, Qt::AlignHCenter);
    auto *text = makeLabel(name.size() > 22 ? name.left(21) + QString::fromUtf8("\u2026") : name,
                           "GridName", Qt::AlignHCenter | Qt::AlignTop);
    text->setWordWrap(true);
    text->setAttribute(Qt::WA_TransparentForMouseEvents);
    v->addWidget(text, 1);

    if (starred) {
        auto *star = new QLabel(this);
        star->setPixmap(Icons::pixmap(Icons::Star, 18, Theme::Star));
        star->setFixedSize(18, 18);
        star->move(TILE_W - 30, 10);
        star->setAttribute(Qt::WA_TransparentForMouseEvents);
    }

    m_hold.setSingleShot(true);
    m_hold.setInterval(600);
    connect(&m_hold, &QTimer::timeout, this, [this]() {
        if (m_pressed) { m_long = true; emit longPressed(); }
    });
}

void GridTile::mousePressEvent(QMouseEvent *e)
{
    if (e->button() == Qt::LeftButton) {
        m_pressed = true;
        m_long = false;
        m_hold.start();
    }
}

void GridTile::mouseReleaseEvent(QMouseEvent *e)
{
    m_hold.stop();
    if (e->button() == Qt::RightButton) {
        if (rect().contains(e->position().toPoint())) emit rightClicked();
    } else if (e->button() == Qt::LeftButton) {
        const bool wasLong = m_long;
        m_pressed = m_long = false;
        if (!wasLong && rect().contains(e->position().toPoint()))
            emit clicked();
    }
}

AppsScreen::AppsScreen(const QSize &screen, QWidget *parent) : QWidget(parent)
{
    setObjectName("AppsScreen");
    setAttribute(Qt::WA_StyledBackground);
    resize(screen);

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    auto *header = new QWidget;
    header->setFixedHeight(HEAD_H);
    auto *hh = new QHBoxLayout(header);
    hh->setContentsMargins(40, 0, 40, 0);
    hh->setSpacing(0);

    auto *left = new QWidget;
    left->setFixedWidth(400);
    auto *lh = new QHBoxLayout(left);
    lh->setContentsMargins(0, 0, 0, 0);
    lh->setSpacing(16);
    auto *titles = new QVBoxLayout;
    titles->setSpacing(0);
    titles->addWidget(makeLabel("Apps", "ScreenTitle"));
    m_count = makeLabel("Loading...", "Muted");
    titles->addWidget(m_count);
    lh->addLayout(titles);
    lh->setAlignment(titles, Qt::AlignVCenter);
    auto makeTab = [&](const QString &text) {
        auto *tab = new QPushButton(text);
        tab->setObjectName("Tab");
        tab->setFixedSize(84, 32);
        tab->setFocusPolicy(Qt::NoFocus);
        tab->setCursor(Qt::PointingHandCursor);
        lh->addWidget(tab);
        return tab;
    };
    m_tabAll = makeTab("All");
    m_tabStar = makeTab(QString::fromUtf8("\u2605 Starred"));
    lh->addStretch(1);

    m_search = new QLineEdit;
    m_search->setObjectName("ScreenSearch");
    m_search->setPlaceholderText("Search apps");
    m_search->setFixedSize(380, 38);
    m_search->addAction(Icons::icon(Icons::Search, 16, Theme::Muted), QLineEdit::LeadingPosition);
    m_search->installEventFilter(this);

    auto *right = new QWidget;
    right->setFixedWidth(400);
    auto *rh = new QHBoxLayout(right);
    rh->setContentsMargins(0, 0, 0, 0);
    rh->setSpacing(8);
    rh->addStretch(1);
    auto *settings = smallButton("Settings", false, 80, 32);
    auto *close = smallButton("Close", false, 80, 32);
    rh->addWidget(settings);
    rh->addWidget(close);

    hh->addWidget(left);
    hh->addStretch(1);
    hh->addWidget(m_search);
    hh->addStretch(1);
    hh->addWidget(right);
    root->addWidget(header);

    const int viewW = screen.width() - 2 * SIDE;
    const int viewH = screen.height() - HEAD_H - FOOT_H;
    m_cols = qBound(3, viewW / TILE_W, 12);
    m_rows = qBound(2, viewH / TILE_H, 6);

    auto *mid = new QHBoxLayout;
    mid->setContentsMargins(0, 0, 0, 0);
    mid->setSpacing(0);
    auto makeArrow = [](int dir) {
        auto *b = new QToolButton;
        b->setObjectName("PageArrow");
        b->setIcon(Icons::icon(Icons::Chevron, 20, Theme::Text, dir));
        b->setIconSize(QSize(20, 20));
        b->setFixedSize(44, 44);
        b->setCursor(Qt::PointingHandCursor);
        b->setFocusPolicy(Qt::NoFocus);
        return b;
    };
    m_prev = makeArrow(3);
    m_next = makeArrow(1);
    auto sideColumn = [](QToolButton *btn) {
        auto *w = new QWidget;
        w->setFixedWidth(SIDE);
        auto *v = new QVBoxLayout(w);
        v->setContentsMargins(0, 0, 0, 0);
        v->addWidget(btn, 0, Qt::AlignCenter);
        return w;
    };
    mid->addWidget(sideColumn(m_prev));
    auto *view = new QWidget;
    m_grid = new QGridLayout(view);
    m_grid->setContentsMargins(0, 0, 0, 0);
    m_grid->setSpacing(0);
    m_grid->setAlignment(Qt::AlignCenter);
    mid->addWidget(view, 1);
    mid->addWidget(sideColumn(m_next));
    root->addLayout(mid, 1);

    auto *foot = new QWidget;
    foot->setFixedHeight(FOOT_H);
    m_dots = new QHBoxLayout(foot);
    m_dots->setContentsMargins(0, 0, 0, 0);
    m_dots->setSpacing(14);
    root->addWidget(foot);

    connect(m_tabAll, &QPushButton::clicked, this, [this]() { m_starredView = false; m_page = 0; styleTabs(); refilter(); });
    connect(m_tabStar, &QPushButton::clicked, this, [this]() { m_starredView = true; m_page = 0; styleTabs(); refilter(); });
    connect(m_prev, &QToolButton::clicked, this, [this]() { go(m_page - 1); });
    connect(m_next, &QToolButton::clicked, this, [this]() { go(m_page + 1); });
    connect(close, &QPushButton::clicked, this, &AppsScreen::closeRequested);
    connect(settings, &QPushButton::clicked, this, &AppsScreen::settingsRequested);
    m_debounce.setSingleShot(true);
    m_debounce.setInterval(120);
    connect(&m_debounce, &QTimer::timeout, this, [this]() { m_page = 0; refilter(); });
    connect(m_search, &QLineEdit::textChanged, this, [this]() { m_debounce.start(); });
    connect(m_search, &QLineEdit::returnPressed, this, [this]() {
        if (!m_filtered.isEmpty()) emit launchRequested(m_filtered.first());
    });
    connect(&Store::i(), &Store::appsChanged, this, &AppsScreen::refilter);
    connect(&Store::i(), &Store::iconsUpdated, this, [this]() { if (isVisible()) rebuildPage(); });

    styleTabs();
    Store::i().reloadApps();
    refilter();
}

void AppsScreen::focusSearch()
{
    m_search->setFocus();
}

void AppsScreen::styleTabs()
{
    m_tabAll->setProperty("active", !m_starredView);
    m_tabStar->setProperty("active", m_starredView);
    repolish(m_tabAll);
    repolish(m_tabStar);
}

int AppsScreen::pageCount() const
{
    const int per = m_cols * m_rows;
    return qMax(1, (m_filtered.size() + per - 1) / per);
}

void AppsScreen::refilter()
{
    const Store &st = Store::i();
    if (!st.appsLoaded) {
        m_count->setText("Loading...");
        return;
    }
    const QString q = m_search->text().trimmed();
    m_filtered.clear();
    for (const Sys::AppEntry &a : st.apps) {
        if (m_starredView && !st.isStarred(a.name)) continue;
        if (!q.isEmpty() && !a.name.contains(q, Qt::CaseInsensitive)) continue;
        m_filtered << a;
    }
    m_count->setText(q.isEmpty() && !m_starredView ? QString("%1 apps").arg(st.apps.size())
                                                   : QString("%1 of %2 apps").arg(m_filtered.size()).arg(st.apps.size()));
    m_page = qBound(0, m_page, pageCount() - 1);
    rebuildPage();
}

void AppsScreen::rebuildPage()
{
    clearLayout(m_grid);
    const int per = m_cols * m_rows;
    const int first = m_page * per;
    if (m_filtered.isEmpty()) {
        auto *l = makeLabel(m_starredView ? "No starred apps yet. Long-press an app to star it." : "No apps found",
                            "MutedMenu", Qt::AlignCenter);
        m_grid->addWidget(l, 0, 0);
        l->show();
    }
    Store &st = Store::i();
    for (int i = 0; i < per && first + i < m_filtered.size(); ++i) {
        const Sys::AppEntry app = m_filtered[first + i];
        auto *t = new GridTile(app.name, st.appIcon(app, ICON), st.isStarred(app.name), false);
        connect(t, &GridTile::clicked, this, [this, app]() { emit launchRequested(app); });
        connect(t, &GridTile::rightClicked, this, [this, app]() { emit pinRequested(app); });
        connect(t, &GridTile::longPressed, this, [this, app]() {
            Store::i().toggleStar(app.name);
            QTimer::singleShot(0, this, [this]() { refilter(); });
        });
        m_grid->addWidget(t, i / m_cols, i % m_cols);
        t->show();
    }

    clearLayout(m_dots);
    const int pages = pageCount();
    m_dots->addStretch(1);
    if (pages > 1) {
        for (int i = 0; i < pages; ++i) {
            auto *dot = new QFrame;
            dot->setObjectName("Dot");
            dot->setProperty("active", i == m_page);
            const int d = i == m_page ? 10 : 8;
            dot->setFixedSize(d, d);
            m_dots->addWidget(dot, 0, Qt::AlignVCenter);
            dot->show();
        }
    }
    m_dots->addStretch(1);
    m_prev->setVisible(m_page > 0);
    m_next->setVisible(m_page < pages - 1);
}

void AppsScreen::go(int page)
{
    page = qBound(0, page, pageCount() - 1);
    if (page == m_page) return;
    m_page = page;
    rebuildPage();
}

void AppsScreen::wheelEvent(QWheelEvent *e)
{
    if (e->angleDelta().y() < 0) go(m_page + 1);
    else if (e->angleDelta().y() > 0) go(m_page - 1);
}

void AppsScreen::keyPressEvent(QKeyEvent *e)
{
    switch (e->key()) {
    case Qt::Key_Escape: emit closeRequested(); break;
    case Qt::Key_PageDown: go(m_page + 1); break;
    case Qt::Key_PageUp: go(m_page - 1); break;
    default: QWidget::keyPressEvent(e);
    }
}

bool AppsScreen::eventFilter(QObject *obj, QEvent *e)
{
    if (obj == m_search && e->type() == QEvent::KeyPress) {
        auto *k = static_cast<QKeyEvent *>(e);
        if (k->key() == Qt::Key_Escape) { emit closeRequested(); return true; }
        if (k->key() == Qt::Key_PageDown) { go(m_page + 1); return true; }
        if (k->key() == Qt::Key_PageUp) { go(m_page - 1); return true; }
    }
    return QWidget::eventFilter(obj, e);
}
