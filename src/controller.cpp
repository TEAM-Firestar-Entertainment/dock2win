#include "controller.h"
#include "appsscreen.h"
#include "flyouts.h"
#include "glow.h"
#include "zoomlayer.h"
#include "custombuttons.h"
#include "icons.h"
#include "notifcenter.h"
#include "permprompt.h"
#include "pullshade.h"
#include "settingswindow.h"
#include "metrics.h"
#include "theme.h"
#include "winapi.h"

#include <QApplication>
#include <QLayout>
#include <QJsonDocument>
#include <QDate>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QLocale>
#include <QScreen>
#include <QCursor>
#include <QFontMetrics>
#include <QTime>
#include <QVBoxLayout>

namespace {

int barH() { return S(60); }
int gap() { return S(8); }

const QSet<QString> kNotApps = {"applicationframehost.exe", "textinputhost.exe", "systemsettings.exe"};

Qt::WindowFlags barFlags()
{
    return Qt::Tool | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint | Qt::WindowDoesNotAcceptFocus |
           Qt::NoDropShadowWindowHint;
}

QWidget *makeHost(QWidget *content, Qt::WindowFlags flags, bool fixedSize)
{
    auto *host = new QWidget(nullptr, flags);
    host->setAttribute(Qt::WA_TranslucentBackground);
    host->setAttribute(Qt::WA_ShowWithoutActivating);
    auto *lay = new QVBoxLayout(host);
    lay->setContentsMargins(0, 0, 0, 0);
    lay->setSpacing(0);
    if (fixedSize) lay->setSizeConstraint(QLayout::SetFixedSize);
    lay->addWidget(content);
    return host;
}

QScreen *primary() { return QGuiApplication::primaryScreen(); }

QString barPos() { return Store::i().str("bar_position", "bottom"); }
QString appsPos() { return Store::i().str("apps_bar_position", "bottom"); }
Qt::Orientation orientOf(const QString &pos) { return barVertical(pos) ? Qt::Vertical : Qt::Horizontal; }
int edgeCode(const QString &pos) { return pos == "left" ? 0 : pos == "top" ? 1 : pos == "right" ? 2 : 3; }
int chevronFor(const QString &pos) { return pos == "left" ? 1 : pos == "right" ? 3 : pos == "top" ? 2 : 0; }

QString entryBaseName(const QString &exe) { return QFileInfo(exe).fileName().toLower(); }

}

Revealer::Revealer(std::function<void()> apply, QObject *parent)
    : QObject(parent), m_anim(new QVariantAnimation(this)), m_apply(std::move(apply))
{
    m_anim->setDuration(180);
    m_anim->setEasingCurve(QEasingCurve::OutCubic);
    connect(m_anim, &QVariantAnimation::valueChanged, this, [this](const QVariant &v) {
        value = v.toDouble();
        m_apply();
    });
}

void Revealer::go(bool show)
{
    const double g = show ? 1.0 : 0.0;
    if (g == goal) return;
    goal = g;
    m_anim->stop();
    m_anim->setStartValue(value);
    m_anim->setEndValue(g);
    m_anim->start();
}

Controller::Controller(QObject *parent) : QObject(parent)
{
    Store &st = Store::i();
    connect(&st, &Store::settingsChanged, this, &Controller::applySettings);
    connect(&st, &Store::pinnedChanged, this, [this]() { m_sig.clear(); refreshEntries(); });
    connect(&st, &Store::iconsUpdated, this, [this]() { m_sig.clear(); refreshEntries(); });
    connect(&st, &Store::notificationsChanged, this, [this]() { tools()->setBadge(Store::i().unread()); });

    m_notif = new NotificationCenter(this);
    m_perm = new PermissionPrompt(this);
    m_shade = new PullShade(this);
    m_shade->closeFlyouts = [this]() { if (m_popup) m_popup->close(); hideTip(); };
    m_notif->setTopInset([this]() {
        int inset = 0;
        const bool topMain = Store::i().str("bar_position", "bottom") == "top";
        if (m_hostSingle && topMain) inset = barH();
        if (m_hostPill && topMain) inset = qMax(inset, gap() + m_hostPill->height());
        if (m_hostDock && Store::i().str("apps_bar_position", "bottom") == "top") inset = qMax(inset, gap() + m_hostDock->height());
        return inset;
    });
    m_tipTimer.setSingleShot(true);
    m_tipTimer.setInterval(350);
    connect(&m_tipTimer, &QTimer::timeout, this, [this]() {
        if (m_tipAnchor) showTip(m_tipAnchor, m_tipText);
    });

    auto wire = [this](QTimer &t, int ms, void (Controller::*fn)()) {
        t.setInterval(ms);
        connect(&t, &QTimer::timeout, this, fn);
    };
    wire(m_scan, 700, &Controller::refreshEntries);
    wire(m_clock, 1000, &Controller::updateClock);
    wire(m_tray, 1500, &Controller::updateTray);
    wire(m_wifiTimer, 10000, &Controller::pollWifi);
    wire(m_fullscreen, 300, &Controller::pollFullscreen);
    m_zoomTimer.setInterval(16);
    connect(&m_zoomTimer, &QTimer::timeout, this, &Controller::zoomTick);
    m_autohide.setInterval(80);
    connect(&m_autohide, &QTimer::timeout, this, &Controller::autohideTick);
    m_files.setInterval(1000);
    connect(&m_files, &QTimer::timeout, &st, &Store::pollFiles);
}

Controller::~Controller()
{
    quit();
}

AppItems *Controller::items() const { return m_single ? m_single->items : m_dock->items; }
ToolsStrip *Controller::tools() const { return m_single ? m_single->tools : m_pill->tools; }
Tile *Controller::gridTile() const { return m_single ? m_single->grid : m_dock->grid; }
QWidget *Controller::mainBar() const { return m_hostSingle ? m_hostSingle : m_hostDock; }

TrayItems Controller::trayItems() const
{
    const Store &s = Store::i();
    TrayItems t;
    t.wifi = s.flag("show_wifi", true);
    t.sound = s.flag("show_sound", true);
    t.battery = s.flag("show_battery", true);
    t.clock = s.flag("show_clock", true);
    t.arrow = s.flag("show_arrow", true);
    t.extras = s.flag("show_extras", false);
    t.bell = s.flag("show_bell", false);
    return t;
}

void Controller::start()
{
    Store::i().startNotifyServer();
    Store::i().reloadApps();
    m_lookSig = lookSignature();
    Theme::apply(*qApp, Store::i().settings());
    buildBars();
    pollWifi();
    m_notif->configure();
    m_perm->configure();
    m_shade->configure();
    m_scan.start(); m_clock.start(); m_tray.start(); m_wifiTimer.start(); m_fullscreen.start(); m_files.start(); m_autohide.start();
    updateHider();
}

void Controller::quit()
{
    static bool done = false;
    if (done) return;
    done = true;
    if (m_hiderOn) winapi::taskbarHiderStop();
    if (m_shade) m_shade->stop();
    teardownBars();
    if (qApp) qApp->quit();
}

void Controller::teardownBars()
{
    hideTip();
    if (m_popup) m_popup->close();
    if (m_appBarSet && m_hostSingle)
        winapi::appBarRemove(static_cast<unsigned long long>(m_hostSingle->winId()));
    m_appBarSet = false;
    delete m_hostSingle; m_hostSingle = nullptr; m_single = nullptr;
    delete m_hostDock;   m_hostDock = nullptr;   m_dock = nullptr;
    delete m_hostPill;   m_hostPill = nullptr;   m_pill = nullptr;
    delete m_revDock; m_revDock = nullptr;
    delete m_revPill; m_revPill = nullptr;
    zoomEnd();
    delete m_zoom; m_zoom = nullptr;
    delete m_glow; m_glow = nullptr;
    m_glowKey.clear();
}

void Controller::fitHosts()
{
    for (QWidget *h : {m_hostDock, m_hostPill}) {
        if (!h) continue;
        h->layout()->activate();
        h->adjustSize();
    }
}

void Controller::buildBars()
{
    teardownBars();
    const bool dual = Store::i().flag("dual_bars", false);
    if (dual) {
        m_dock = new Dock(orientOf(appsPos()));
        m_dock->setProperty("round", Store::i().flag("apps_bar_round", true));
        m_pill = new ToolsPill(orientOf(barPos()));
        m_pill->setProperty("round", Store::i().flag("apps_bar_round", true));
        m_hostDock = makeHost(m_dock, barFlags(), true);
        m_hostPill = makeHost(m_pill, barFlags(), true);
        m_revDock = new Revealer([this]() { applyReveal(); }, this);
        m_revPill = new Revealer([this]() { applyReveal(); }, this);
    } else {
        m_single = new SingleBar(orientOf(barPos()));
        m_hostSingle = makeHost(m_single, barFlags(), false);
    }

    Tile *grid = gridTile();
    ToolsStrip *t = tools();
    t->setItems(trayItems());
    t->setChevron(chevronFor(barPos()));

    wireTile(grid, []() { return QString("Apps"); });
    connect(grid, &QToolButton::clicked, this, [this, grid]() {
        toggleApps(grid, Store::i().str("apps_view", "menu") == "fullscreen");
    });
    connect(grid, &Tile::rightClicked, this, [this, grid]() {
        toggleApps(grid, Store::i().str("apps_view", "menu") != "fullscreen");
    });

    wireTile(t->gear, []() { return QString("Settings"); });
    connect(t->gear, &QToolButton::clicked, this, &Controller::openSettingsApp);

    wireTile(t->extras, []() { return QString("Extra features"); });
    connect(t->extras, &QToolButton::clicked, this, [this]() {
        togglePopup("extras", tools()->extras, Qt::AlignRight, []() { return new ExtrasFlyout; });
    });

    wireTile(t->tray, [this]() {
        const Sys::Volume v = Sys::volume();
        const Sys::Battery b = Sys::battery();
        QStringList lines;
        lines << (m_wifiName.isEmpty() ? "Wi-Fi: not connected" : "Wi-Fi: " + m_wifiName);
        if (v.ok) lines << (v.muted ? "Volume: muted" : QString("Volume: %1%").arg(v.level));
        if (b.present) lines << QString("Battery: %1%%2").arg(b.percent).arg(b.charging ? " (charging)" : "");
        return lines.join('\n');
    });
    connect(t->tray, &QToolButton::clicked, this, [this]() {
        if (Store::i().str("tray_menu", "windows") != "custom") {
            if (m_popup) m_popup->close();
            winapi::pressKeys({0x5B, 0x41});
            return;
        }
        togglePopup("tray", tools()->tray, Qt::AlignRight, []() { return new TrayFlyout; });
    });

    wireTile(t->bell, []() {
        const int n = Store::i().unread();
        return n > 0 ? QString("%1 new notification%2").arg(n).arg(n == 1 ? "" : "s") : QString("No new notifications");
    });
    connect(t->bell, &QToolButton::clicked, this, [this]() {
        if (Store::i().str("bell_menu", "windows") != "custom") {
            if (m_popup) m_popup->close();
            winapi::pressKeys(winapi::windowsBuild() >= 22000 ? std::vector<int>{0x5B, 0x4E}
                                                              : std::vector<int>{0x5B, 0x41});
            return;
        }
        togglePopup("bell", tools()->bell, Qt::AlignRight, []() { return new NotificationFlyout; });
    });

    wireTile(t->chevron, []() { return QString("More apps"); });
    connect(t->chevron, &QToolButton::clicked, this, [this]() {
        togglePopup("overflow", tools()->chevron, Qt::AlignRight, [this]() {
            QList<BarEntry> rest;
            for (int i = m_visible; i < m_entries.size(); ++i)
                rest << BarEntry{m_entries[i].name, m_entries[i].icon, m_entries[i].state};
            auto *f = new OverflowFlyout(rest);
            connect(f, &OverflowFlyout::entryClicked, this, [this](int i) { entryClicked(m_visible + i); });
            return f;
        });
    });

    AppItems *it = items();
    connect(it, &AppItems::entryClicked, this, &Controller::entryClicked);
    connect(it, &AppItems::entryRightClicked, this, &Controller::entryContext);
    connect(it, &AppItems::entryHovered, this, [this](int i, bool in) {
        if (zoomFactor() > 0) {
            if (in && !m_popup) m_zoomTimer.start();
            return;
        }
        if (!in) { hideTip(); return; }
        if (i < 0 || i >= items()->tiles.size() || i >= m_entries.size()) return;
        const Entry &e = m_entries[i];
        QString text = e.name;
        if (e.hwnds.size() > 1) text += QString(" (%1 windows)").arg(e.hwnds.size());
        m_tipAnchor = items()->tiles[i];
        m_tipText = text;
        m_tipTimer.start();
    });

    for (const CustomButton &cb : CustomButtons::load()) {
        const bool hasIcon = !cb.icon.isEmpty() && QFileInfo::exists(cb.icon);
        const QPixmap pm = hasIcon ? Store::i().fileIcon(cb.icon, cb.title, S(22)) : Icons::discLetterIcon(cb.title, S(22));
        auto *tile = new Tile(QIcon(pm), S(22), QSize(S(40), S(40)));
        wireTile(tile, [title = cb.title]() { return title; });
        connect(tile, &QToolButton::clicked, this, [this, cb]() {
            hideTip();
            if (m_popup) m_popup->close();
            CustomButtons::run(cb);
        });
        if (cb.side == "left") {
            if (m_single) m_single->addLeftTile(tile);
            else m_dock->addLeftTile(tile);
        } else {
            tools()->addCustomTile(tile);
        }
    }
    if (m_single) m_single->setAlignLeft(Store::i().str("dock_align", "center") == "left");
    placeBars();
    for (QWidget *w : {m_hostSingle, m_hostDock, m_hostPill})
        if (w) w->setVisible(!m_hidden);
    registerAppBar();
    updateGlow();
    m_sig.clear();
    updateClock();
    updateTray();
    tools()->setBadge(Store::i().unread());
    refreshEntries();
}

void Controller::placeBars()
{
    const QRect geo = primary()->geometry();
    const QString mainPos = barPos();
    if (m_hostSingle) {
        QRect r;
        if (mainPos == "left") r = QRect(geo.left(), geo.top(), barH(), geo.height());
        else if (mainPos == "right") r = QRect(geo.right() + 1 - barH(), geo.top(), barH(), geo.height());
        else if (mainPos == "top") r = QRect(geo.left(), geo.top(), geo.width(), barH());
        else r = QRect(geo.left(), geo.bottom() + 1 - barH(), geo.width(), barH());
        m_hostSingle->setGeometry(r);
        updateGlow();
        return;
    }
    fitHosts();
    auto restFor = [&](QWidget *host, const QString &pos, bool corner) {
        const QSize sz = host->size();
        int x, y;
        if (barVertical(pos)) {
            x = pos == "left" ? geo.left() + gap() : geo.right() + 1 - sz.width() - gap();
            y = corner ? geo.bottom() + 1 - sz.height() - gap() : geo.top() + (geo.height() - sz.height()) / 2;
        } else {
            y = pos == "top" ? geo.top() + gap() : geo.bottom() + 1 - sz.height() - gap();
            x = corner ? geo.right() + 1 - sz.width() - gap() : geo.left() + (geo.width() - sz.width()) / 2;
        }
        return QRect(QPoint(x, y), sz);
    };
    m_restDock = restFor(m_hostDock, appsPos(), false);
    m_restPill = restFor(m_hostPill, mainPos, true);
    applyReveal();
}

void Controller::applyReveal()
{
    if (!m_hostDock || !m_hostPill) return;
    const QRect geo = primary()->geometry();
    const Store &st = Store::i();
    auto place = [&](QWidget *host, const QRect &rest, Revealer *rev, bool active, const QString &pos) {
        QPoint off(0, 0);
        const double hidden = active && rev ? 1.0 - rev->value : 0.0;
        if (hidden > 0) {
            if (pos == "top") off.setY(-qRound((rest.bottom() + 1 - geo.top() + 2) * hidden));
            else if (pos == "left") off.setX(-qRound((rest.right() + 1 - geo.left() + 2) * hidden));
            else if (pos == "right") off.setX(qRound((geo.right() + 1 - rest.left() + 2) * hidden));
            else off.setY(qRound((geo.bottom() + 1 - rest.top() + 2) * hidden));
        }
        host->move(rest.topLeft() + off);
    };
    place(m_hostDock, m_restDock, m_revDock, st.flag("apps_bar_autohide", false), appsPos());
    place(m_hostPill, m_restPill, m_revPill, st.flag("tools_bar_autohide", false), barPos());
}

QRect Controller::hotZone(const QRect &rest, const QString &pos, bool revealed) const
{
    const QRect geo = primary()->geometry();
    const int m = 8, sliver = 3;
    if (pos == "top")
        return QRect(rest.x() - m, geo.top(), rest.width() + 2 * m, revealed ? rest.bottom() + 1 - geo.top() + m : sliver);
    if (pos == "left")
        return QRect(geo.left(), rest.y() - m, revealed ? rest.right() + 1 - geo.left() + m : sliver, rest.height() + 2 * m);
    if (pos == "right") {
        const int x = revealed ? rest.left() - m : geo.right() + 1 - sliver;
        return QRect(x, rest.y() - m, geo.right() + 1 - x, rest.height() + 2 * m);
    }
    const int y = revealed ? rest.top() - m : geo.bottom() + 1 - sliver;
    return QRect(rest.x() - m, y, rest.width() + 2 * m, geo.bottom() + 1 - y);
}

double Controller::zoomFactor() const
{
    const QString z = Store::i().str("icon_zoom", "off");
    return z == "small" ? 1.6 : z == "large" ? 2.2 : 0.0;
}

QPoint Controller::cursorPos() const
{
    static const QByteArray over = qgetenv("D2W_CURSOR");
    if (!over.isEmpty()) {
        const QList<QByteArray> p = over.split(',');
        if (p.size() == 2) return QPoint(p[0].toInt(), p[1].toInt());
    }
    return QCursor::pos();
}

void Controller::zoomEnd()
{
    m_zoomTimer.stop();
    m_zoomCur.clear();
    if (m_zoom) m_zoom->hide();
}

void Controller::zoomTick()
{
    const double factor = zoomFactor();
    QWidget *host = m_hostSingle ? m_hostSingle : m_hostDock;
    if (factor <= 0 || !host || m_entries.isEmpty()) return zoomEnd();
    AppItems *it = items();
    const QString edge = m_single ? barPos() : appsPos();
    const bool vert = barVertical(edge);
    const QRect bar = host->geometry();

    struct Box { int index; QRect geo; int pitch; };
    QList<Box> boxes;
    for (int i = 0; i < it->tiles.size() && i < m_entries.size(); ++i) {
        Tile *t = it->tiles[i];
        if (m_entries[i].zoomIcon.isNull() || t->width() <= 1) continue;
        const int px = t->iconSize().width();
        boxes.append({i, QRect(t->mapToGlobal(QPoint((t->width() - px) / 2, (t->height() - px) / 2)), QSize(px, px)),
                      (vert ? t->height() : t->width()) + 2 * S(3)});
    }
    if (boxes.isEmpty()) return zoomEnd();

    const QRect screen = primary()->geometry();
    const int big = qRound(boxes[0].geo.width() * factor) + 2, room = 40, ext = big + 180;
    QRect area;
    if (edge == "top") area = QRect(bar.left() - ext, bar.top(), bar.width() + 2 * ext, bar.height() + big + room);
    else if (edge == "left") area = QRect(bar.left(), bar.top() - ext, bar.width() + big + room, bar.height() + 2 * ext);
    else if (edge == "right") area = QRect(bar.left() - big - room, bar.top() - ext, bar.width() + big + room, bar.height() + 2 * ext);
    else area = QRect(bar.left() - ext, bar.top() - big - room, bar.width() + 2 * ext, bar.height() + big + room);
    area = area.intersected(screen);

    if (!m_zoom) {
        m_zoom = new ZoomLayer;
        m_zoom->onClick = [this](int i, Qt::MouseButton b) {
            zoomEnd();
            if (b == Qt::LeftButton) entryClicked(i);
            else if (b == Qt::RightButton) entryContext(i);
        };
    }
    const QPoint pos = cursorPos();
    const QRect itemsRect(it->mapToGlobal(QPoint(0, 0)), it->size());
    const bool onLayer = m_zoom->isVisible() && m_zoom->containsPointer(pos);
    const bool inItems = vert ? (pos.y() >= itemsRect.top() && pos.y() <= itemsRect.bottom() && pos.x() >= bar.left() && pos.x() <= bar.right())
                              : (pos.x() >= itemsRect.left() && pos.x() <= itemsRect.right() && pos.y() >= bar.top() && pos.y() <= bar.bottom());
    const bool over = (inItems || onLayer) && !m_popup && !m_hidden;

    bool busy = over;
    struct Shown { double cur; int index; QRect rect; };
    QList<Shown> shown;
    for (const Box &b : boxes) {
        double target = 1.0;
        if (over) {
            const int along = vert ? qAbs(pos.y() - b.geo.center().y()) : qAbs(pos.x() - b.geo.center().x());
            const double t = qMax(0.0, 1.0 - along / (b.pitch * 2.0));
            target = 1.0 + (factor - 1.0) * t * t * (3.0 - 2.0 * t);
        }
        double cur = m_zoomCur.value(b.index, 1.0);
        cur += (target - cur) * 0.4;
        if (qAbs(target - cur) < 0.004) cur = target; else busy = true;
        m_zoomCur[b.index] = cur;
        if (cur < 1.02) continue;
        const int size = qRound(b.geo.width() * cur);
        const QPoint c = b.geo.center();
        QRect r;
        if (vert) r = QRect(edge == "left" ? b.geo.left() : b.geo.right() + 1 - size, c.y() - size / 2, size, size);
        else r = QRect(c.x() - size / 2, edge == "top" ? b.geo.top() : b.geo.bottom() + 1 - size, size, size);
        shown.append({cur, b.index, r});
    }

    if (!shown.isEmpty()) {
        std::sort(shown.begin(), shown.end(), [](const Shown &a, const Shown &b) { return a.cur < b.cur; });
        QList<ZoomLayer::Tile> tiles;
        for (const Shown &s : std::as_const(shown)) tiles.append({s.index, s.rect, m_entries[s.index].zoomIcon});
        const Shown &topTile = shown.last();
        bool hasLabel = false;
        QRect labelRect;
        QString text;
        QFont font = qApp->font();
        font.setFamily("Segoe UI");
        font.setPixelSize(qMax(9, qRound(12 * Metrics::k())));
        if (topTile.cur >= 1 + (factor - 1) * 0.6) {
            text = m_entries[topTile.index].name;
            if (text.size() > 32) text = text.left(31) + QString::fromUtf8("\u2026");
            const QFontMetrics fm(font);
            const int pad = qRound(7 * Metrics::k()), gap = qRound(8 * Metrics::k());
            const int w = fm.horizontalAdvance(text) + 2 * pad, h = fm.height() + 2 * pad;
            int x, y;
            if (vert) {
                x = edge == "left" ? topTile.rect.right() + gap : topTile.rect.left() - gap - w;
                y = topTile.rect.center().y() - h / 2;
            } else {
                x = topTile.rect.center().x() - w / 2;
                y = edge == "top" ? topTile.rect.bottom() + gap : topTile.rect.top() - gap - h;
            }
            x = qMax(area.left() + 2, qMin(x, area.right() - w - 2));
            y = qMax(area.top() + 2, qMin(y, area.bottom() - h - 2));
            labelRect = QRect(x, y, w, h);
            hasLabel = true;
        }
        m_zoom->present(area, tiles, hasLabel, labelRect, text, font);
    } else {
        m_zoom->hide();
    }
    if (!busy) zoomEnd();
}

void Controller::updateGlow()
{
    const Store &st = Store::i();
    const QString mode = st.str("glow_mode", "off");
    if (!m_hostSingle || mode == "off" || m_hidden) {
        if (m_glow) m_glow->hide();
        m_glowKey.clear();
        return;
    }
    const int size = qMax(2, qRound(st.num("glow_size", 14) * Metrics::k()));
    const bool glowMode = mode == "glow";
    const QString pos = barPos();
    QColor color = Theme::Accent;
    QPoint shift(0, 0);
    if (!glowMode) {
        const int d = qMax(1, size / 3);
        color = Qt::black;
        shift = pos == "top" ? QPoint(0, d) : pos == "left" ? QPoint(d, 0) : pos == "right" ? QPoint(-d, 0) : QPoint(0, -d);
    }
    const QRect rect = m_hostSingle->geometry();
    const QString key = QString("%1,%2,%3,%4|%5|%6|%7|%8,%9").arg(rect.x()).arg(rect.y()).arg(rect.width()).arg(rect.height())
                            .arg(size).arg(mode, color.name()).arg(shift.x()).arg(shift.y());
    if (key == m_glowKey && m_glow && m_glow->isVisible()) return;
    m_glowKey = key;
    if (!m_glow) m_glow = new GlowWindow;
    m_glow->present(Glow::render(rect.width(), rect.height(), size, glowMode, color, shift), rect.topLeft() - QPoint(size, size));
}

void Controller::autohideTick()
{
    if (!m_hostDock || !m_revDock || !m_revPill) return;
    if (m_hidden) { m_revDock->go(true); m_revPill->go(true); return; }
    const Store &st = Store::i();
    const QPoint pos = QCursor::pos();
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    const bool dockBusy = m_screen || (m_popup && m_popupInDock) || (m_zoom && m_zoom->isVisible());
    const bool pillBusy = m_popup && m_popupInPill;
    struct Item { Revealer *rev; bool active; QString pos; bool busy; QRect rest; };
    const Item items[] = {
        {m_revDock, st.flag("apps_bar_autohide", false), appsPos(), dockBusy, m_restDock},
        {m_revPill, st.flag("tools_bar_autohide", false), barPos(), pillBusy, m_restPill}};
    for (const Item &it : items) {
        if (!it.active) { it.rev->go(true); continue; }
        if (it.busy || hotZone(it.rest, it.pos, it.rev->goal >= 1.0).contains(pos)) {
            it.rev->seen = now;
            it.rev->go(true);
        } else if (now - it.rev->seen > 400) {
            it.rev->go(false);
        }
    }
}

void Controller::registerAppBar()
{
    if (!m_hostSingle)
        return;
    const QScreen *scr = primary();
    const qreal dpr = scr->devicePixelRatio();
    const QRect geo = scr->geometry();
    winapi::Rect want{int(geo.left() * dpr), int(geo.top() * dpr), int((geo.right() + 1) * dpr), int((geo.bottom() + 1) * dpr)};
    const int thickness = int(barH() * dpr);
    const winapi::Rect got = winapi::appBarSet(static_cast<unsigned long long>(m_hostSingle->winId()),
                                               edgeCode(barPos()), want, thickness);
    m_appBarSet = true;
    m_hostSingle->setGeometry(int(got.l / dpr), int(got.t / dpr), int((got.r - got.l) / dpr), int((got.b - got.t) / dpr));
}

QString Controller::lookSignature() const
{
    const Store &st = Store::i();
    QStringList sig;
    for (const char *k : {"dual_bars", "bar_position", "apps_bar_position", "apps_bar_round", "corner_radius", "bar_opacity", "taskbar_scale", "dock_align"})
        sig << st.settings().value(k).toVariant().toString();
    sig << QString::fromUtf8(QJsonDocument(st.settings().value("theme").toObject()).toJson(QJsonDocument::Compact));
    sig << QString::fromUtf8(QJsonDocument(st.settings().value("custom_buttons").toArray()).toJson(QJsonDocument::Compact));
    sig << QString::fromUtf8(QJsonDocument(st.settings().value("tools_buttons").toArray()).toJson(QJsonDocument::Compact));
    return sig.join('|');
}

void Controller::applySettings()
{
    if (!m_hostSingle && !m_hostDock)
        return;
    const QString sig = lookSignature();
    if (sig != m_lookSig) {
        m_lookSig = sig;
        Theme::apply(*qApp, Store::i().settings());
        buildBars();
    } else {
        tools()->setItems(trayItems());
        updateClock();
        updateTray();
        if (!m_single) { m_pill->layout()->activate(); placeBars(); }
        zoomEnd();
        m_sig.clear();
        refreshEntries();
        updateGlow();
    }
    updateHider();
    m_notif->configure();
    m_perm->configure();
    m_shade->configure();
}

void Controller::updateHider()
{
    const bool want = !qApp->property("keepTaskbar").toBool();
    if (want && !m_hiderOn) {
        winapi::taskbarHiderStart(QDir::toNativeSeparators(QCoreApplication::applicationFilePath()).toStdWString());
        m_hiderOn = true;
    } else if (!want && m_hiderOn) {
        winapi::taskbarHiderStop();
        m_hiderOn = false;
    }
}

void Controller::updateClock()
{
    const Store &s = Store::i();
    const bool h24 = s.flag("clock_24h", false), secs = s.flag("clock_seconds", false);
    const QTime now = QTime::currentTime();
    QString time;
    if (h24) time = now.toString(secs ? "HH:mm:ss" : "HH:mm");
    else time = QString("%1:%2%3%5%4").arg(now.hour() % 12 == 0 ? 12 : now.hour() % 12)
                    .arg(now.minute(), 2, 10, QChar('0'))
                    .arg(secs ? QString(":%1").arg(now.second(), 2, 10, QChar('0')) : QString())
                    .arg(now.hour() < 12 ? "AM" : "PM")
                    .arg(tools()->vertical() ? "\n" : " ");
    const QString date = s.flag("clock_date", false)
                             ? QLocale::c().toString(QDate::currentDate(), tools()->vertical() ? "d MMM" : "ddd d MMM") : QString();
    tools()->setClock(time, date);

    if (m_single) m_single->relayout();
    else if (m_pill) {
        m_pill->layout()->activate();
        const QSize before = m_hostPill->size();
        fitHosts();
        if (m_hostPill->size() != before) placeBars();
    }
}

void Controller::updateTray()
{
    const Sys::Volume v = Sys::volume();
    const Sys::Battery b = Sys::battery();
    const int bucket = !v.ok || v.level == 0 ? 0 : v.level < 50 ? 1 : 2;
    tools()->setTray(m_wifiBars, bucket, v.muted, b.percent, b.charging, b.present);
    if (m_single) m_single->relayout();
    else if (m_pill) { m_pill->layout()->activate(); fitHosts(); placeBars(); }
}

void Controller::pollWifi()
{
    runAsync(this, []() { return Sys::wifiLink(); }, [this](Sys::WifiLink l) {
        m_wifiName = l.connected ? l.ssid : QString();
        m_wifiBars = !l.connected ? 0 : l.signal >= 66 ? 3 : l.signal >= 33 ? 2 : 1;
        updateTray();
    });
}

void Controller::pollFullscreen()
{
    QWidget *bar = mainBar();
    if (!bar || !bar->isVisible() && !m_hidden)
        return;
    const winapi::Fullscreen fs = winapi::fullscreenOnMonitor(static_cast<unsigned long long>(bar->winId()));
    const bool hide = fs.covers && !fs.ours;
    if (hide == m_hidden)
        return;
    m_hidden = hide;
    if (m_shade) m_shade->setFullscreen(hide);
    for (QWidget *w : {m_hostSingle, m_hostDock, m_hostPill})
        if (w) w->setVisible(!hide);
    updateGlow();
}

int Controller::maxVisibleApps() const
{
    const QRect geo = primary()->geometry();
    if (m_single) {
        const int total = barVertical(barPos()) ? geo.height() : geo.width();
        return qMax(1, (total - 2 * m_single->edgeReserve()) / S(52));
    }
    const int total = barVertical(appsPos()) ? geo.height() : geo.width();
    int reserve = 2 * S(80) + S(120);
    if (m_hostPill && appsPos() == barPos()) {
        const int pill = barVertical(barPos()) ? m_hostPill->height() : m_hostPill->width();
        reserve = qMax(reserve, 2 * (pill + 2 * gap()) + S(90));
    }
    if (m_dock) reserve += m_dock->leftCount() * S(52);
    return qMax(1, (total - reserve) / S(52));
}

void Controller::refreshEntries()
{
    Store &st = Store::i();
    const QString mode = st.str("bar_apps", "pinned");

    struct Run { QString exe, fullPath; bool anyOpen = false; QList<quint64> hwnds; bool used = false; };
    QHash<QString, Run> runs;
    const auto wins = Sys::openWindows();
    const quint64 fg = Sys::foregroundWindow();
    for (const Sys::OpenWindow &w : wins) {
        const QString exe = Store::normPath(w.exe);
        if (exe.isEmpty() || kNotApps.contains(entryBaseName(exe)))
            continue;
        Run &r = runs[exe];
        r.exe = exe;
        r.fullPath = w.exe;
        r.hwnds << w.hwnd;
        if (!w.minimized) r.anyOpen = true;
        if (w.hwnd == fg) m_front = exe;
    }
    for (const QString &k : runs.keys())
        if (!m_runOrder.contains(k)) m_runOrder << k;
    m_runOrder.removeIf([&](const QString &k) { return !runs.contains(k); });

    auto stateOf = [&](const Run &r) -> QString {
        if (!r.anyOpen) return "minimized";
        return (m_front.isEmpty() || r.exe == m_front) ? "open" : "background";
    };

    QList<Entry> list;
    {
        for (const Pinned &p : st.pinned()) {
            Run *run = runs.contains(p.exe) ? &runs[p.exe] : nullptr;
            if (!run) {
                const QString base = entryBaseName(p.exe);
                for (const QString &k : std::as_const(m_runOrder))
                    if (!runs[k].used && entryBaseName(k) == base) { run = &runs[k]; break; }
            }
            if (!run && mode == "open") continue;
            Entry e;
            e.key = p.id.isEmpty() ? p.exe : p.id;
            e.name = p.name;
            e.exe = p.exe;
            e.pinned = true;
            e.pin = p;
            e.icon = st.fileIcon(p.icon.isEmpty() ? p.path : p.icon, p.name, S(28));
            if (zoomFactor() > 0) e.zoomIcon = st.fileIcon(p.icon.isEmpty() ? p.path : p.icon, p.name, int(S(28) * zoomFactor()) + 2);
            if (run) {
                run->used = true;
                e.state = stateOf(*run);
                e.hwnds = run->hwnds;
                e.runPath = run->fullPath;
            }
            list << e;
        }
    }
    if (mode != "pinned") {
        for (const QString &k : std::as_const(m_runOrder)) {
            Run &r = runs[k];
            if (r.used) continue;
            Entry e;
            e.key = k;
            e.exe = k;
            e.runPath = r.fullPath;
            QString name = Sys::exeDescription(r.fullPath);
            if (name.isEmpty()) {
                name = QFileInfo(r.fullPath).completeBaseName();
                if (!name.isEmpty()) name[0] = name[0].toUpper();
            }
            e.name = name;
            e.icon = st.fileIcon(r.fullPath, name, S(28));
            if (zoomFactor() > 0) e.zoomIcon = st.fileIcon(r.fullPath, name, int(S(28) * zoomFactor()) + 2);
            e.state = stateOf(r);
            e.hwnds = r.hwnds;
            list << e;
        }
    }

    m_visible = st.flag("show_arrow", true) ? qMin(list.size(), maxVisibleApps()) : list.size();
    QStringList keys, states;
    for (int i = 0; i < m_visible; ++i) { keys << list[i].key; states << list[i].state; }
    m_entries = list;
    const QString sig = keys.join('\n') + QString("\n#%1").arg(list.size());
    if (sig != m_sig) {
        m_sig = sig;
        m_zoomCur.clear();
        QList<BarEntry> bar;
        for (int i = 0; i < m_visible; ++i)
            bar << BarEntry{list[i].name, list[i].icon, list[i].state};
        items()->setEntries(bar);
        if (m_single) m_single->relayout();
        else { m_dock->layout()->activate(); fitHosts(); placeBars(); }
    } else {
        items()->setStates(states);
    }
}

void Controller::entryClicked(int i)
{
    hideTip();
    if (i < 0 || i >= m_entries.size())
        return;
    const Entry &e = m_entries[i];
    if (e.hwnds.isEmpty()) {
        if (e.pinned) launchPinned(e.pin);
        return;
    }
    const quint64 fg = Sys::foregroundWindow();
    const int at = e.hwnds.indexOf(fg);
    if (at >= 0) {
        if (e.hwnds.size() == 1) Sys::minimizeWindow(fg);
        else Sys::activateWindow(e.hwnds[(at + 1) % e.hwnds.size()]);
    } else {
        Sys::activateWindow(e.hwnds.first());
    }
    QTimer::singleShot(150, this, &Controller::refreshEntries);
}

void Controller::entryContext(int i)
{
    hideTip();
    if (i < 0 || i >= m_entries.size() || i >= items()->tiles.size())
        return;
    const Entry e = m_entries[i];
    const QString location = e.runPath.isEmpty() ? e.pin.path : e.runPath;
    const bool hasLocation = !location.isEmpty() && QFileInfo::exists(location);
    togglePopup("ctx:" + e.key, items()->tiles[i], Qt::AlignHCenter, [this, e, location, hasLocation]() {
        auto *f = new ContextFlyout(e.name, e.pinned, e.hwnds.size(), hasLocation);
        connect(f, &ContextFlyout::pinToggled, this, [e]() {
            if (e.pinned) Store::i().unpin(e.pin.id);
            else Store::i().pin(e.name, e.runPath);
        });
        connect(f, &ContextFlyout::closeAll, this, [e]() { for (quint64 h : e.hwnds) Sys::closeWindow(h); });
        connect(f, &ContextFlyout::openLocation, this, [location]() { Sys::showInExplorer(location); });
        return f;
    });
}

void Controller::openSettingsApp()
{
    hideTip();
    if (m_settingsWin) {
        m_settingsWin->showNormal();
        m_settingsWin->raise();
        m_settingsWin->activateWindow();
        return;
    }
    auto *w = new SettingsWindow;
    connect(w, &SettingsWindow::quitRequested, this, [this]() { QTimer::singleShot(0, this, &Controller::quit); });
    m_settingsWin = w;
    w->show();
    w->raise();
    w->activateWindow();
}

void Controller::launchPinned(const Pinned &p)
{
    Sys::launch(p.path, p.args, p.cwd);
    QTimer::singleShot(600, this, &Controller::refreshEntries);
}

void Controller::launchApp(const Sys::AppEntry &app)
{
    Sys::launch(app.launch);
    QTimer::singleShot(800, this, &Controller::refreshEntries);
}

void Controller::pinApp(const Sys::AppEntry &app)
{
    const QString target = !app.iconPath.isEmpty() ? app.iconPath : app.launch;
    Store::i().pin(app.name, target);
}

void Controller::toggleApps(QWidget *anchor, bool preferGrid)
{
    hideTip();
    if (preferGrid) {
        if (m_popup) m_popup->close();
        showAppsScreen();
        return;
    }
    togglePopup("apps", anchor, Qt::AlignLeft, [this]() {
        auto *f = new AppsFlyout;
        connect(f, &AppsFlyout::launchRequested, this, &Controller::launchApp);
        connect(f, &AppsFlyout::pinRequested, this, &Controller::pinApp);
        connect(f, &AppsFlyout::openGrid, this, [this]() { QTimer::singleShot(0, this, &Controller::showAppsScreen); });
        return f;
    });
}

void Controller::showAppsScreen()
{
    if (m_screen) { m_screen->close(); return; }
    const QRect geo = primary()->geometry();
    auto *s = new AppsScreen(geo.size());
    QWidget *host = makeHost(s, Qt::Tool | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint | Qt::NoDropShadowWindowHint, false);
    host->setAttribute(Qt::WA_DeleteOnClose);
    host->setAttribute(Qt::WA_ShowWithoutActivating, false);
    host->setGeometry(geo);
    connect(s, &AppsScreen::launchRequested, this, [this, host](const Sys::AppEntry &a) { launchApp(a); host->close(); });
    connect(s, &AppsScreen::pinRequested, this, &Controller::pinApp);
    connect(s, &AppsScreen::settingsRequested, this, [this]() { openSettingsApp(); });
    connect(s, &AppsScreen::closeRequested, host, &QWidget::close);
    m_screen = host;
    host->show();
    host->raise();
    winapi::setTopmost(static_cast<unsigned long long>(host->winId()));
    host->activateWindow();
    s->focusSearch();
}

void Controller::togglePopup(const QString &key, QWidget *anchor, Qt::Alignment align, std::function<Flyout *()> make)
{
    hideTip();
    if (m_popup && m_popupKey == key) {
        m_popup->close();
        return;
    }
    if (key == m_lastClosedKey && m_sinceClose.isValid() && m_sinceClose.elapsed() < 250)
        return;
    if (m_popup)
        m_popup->close();

    Flyout *content = make();
    auto *p = new Popup(content);
    m_popup = p;
    m_popupKey = key;
    connect(p, &Popup::closed, this, [this, key, p]() {
        if (m_popup == p) { m_popup = nullptr; m_popupKey.clear(); }
        m_lastClosedKey = key;
        m_sinceClose.restart();
    });
    m_popupInDock = m_hostDock && m_hostDock->isAncestorOf(anchor);
    m_popupInPill = !m_popupInDock;
    p->openAt(globalRect(anchor), align, 12, orientOf(positionOf(anchor)));
}

QString Controller::positionOf(const QWidget *anchor) const
{
    return (m_hostDock && m_hostDock->isAncestorOf(anchor)) ? appsPos() : barPos();
}

QRect Controller::globalRect(const QWidget *w) const
{
    return QRect(w->mapToGlobal(QPoint(0, 0)), w->size());
}

void Controller::wireTile(Tile *t, std::function<QString()> tipText)
{
    connect(t, &Tile::hoverChanged, this, [this, t, tipText](bool in) {
        if (!in) { hideTip(); return; }
        m_tipAnchor = t;
        m_tipText = tipText();
        m_tipTimer.start();
    });
}

void Controller::showTip(QWidget *anchor, const QString &text)
{
    if (m_popup || text.isEmpty() || !anchor)
        return;
    hideTip();
    auto *label = new Tip(text, nullptr, false);
    QWidget *tip = makeHost(label, Qt::Tool | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint |
                                       Qt::WindowTransparentForInput | Qt::WindowDoesNotAcceptFocus |
                                       Qt::NoDropShadowWindowHint, true);
    tip->adjustSize();
    const QRect r = globalRect(anchor);
    const QRect geo = primary()->geometry();
    const QString pos = positionOf(anchor);
    if (barVertical(pos)) {
        const int y = qBound(geo.top() + 6, r.center().y() - tip->height() / 2, geo.bottom() - tip->height() - 6);
        tip->move(pos == "left" ? r.right() + 11 : r.left() - tip->width() - 10, y);
    } else {
        const bool above = r.center().y() > geo.center().y();
        const int x = qBound(geo.left() + 6, r.center().x() - tip->width() / 2, geo.right() - tip->width() - 6);
        tip->move(x, above ? r.top() - tip->height() - 10 : r.bottom() + 11);
    }
    tip->show();
    m_tip = tip;
}

void Controller::hideTip()
{
    m_tipTimer.stop();
    if (m_tip) { m_tip->close(); m_tip->deleteLater(); m_tip = nullptr; }
}
