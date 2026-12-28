#include "pullshade.h"
#include "icons.h"
#include "metrics.h"
#include "store.h"
#include "system.h"
#include "theme.h"
#include "widgets.h"
#include "winapi.h"

#include <QDate>
#include <QDateTime>
#include <QFontMetrics>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLocale>
#include <QMouseEvent>
#include <QMutex>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QScreen>
#include <QScrollArea>
#include <QTime>
#include <QVBoxLayout>
#include <QtConcurrent>

namespace {
constexpr int HINT_W = 44, HINT_H = 4, HINT_TOP = 6, GRAB_PAD_X = 20, GRAB_PAD_BOTTOM = 8, PANEL_W = 420;
constexpr int DIM_ALPHA = 120, TICK_MS = 250;
constexpr double OPEN_AT = 0.30, KEEP_OPEN_AT = 0.70;

QRect screenGeo() { return QGuiApplication::primaryScreen()->geometry(); }
double clampD(double v, double lo, double hi) { return v < lo ? lo : v > hi ? hi : v; }

QFont uiFont(int px, bool bold = false)
{
    QFont f("Segoe UI");
    f.setPixelSize(S(px));
    f.setBold(bold);
    return f;
}

QString fontCss(int px, bool bold = false) { return QString("font-size:%1px;font-weight:%2;").arg(S(px)).arg(bold ? "bold" : "normal"); }

int cornerRadius() { return qBound(0, Store::i().num("corner_radius", 14), 20); }
int radRow() { return qMax(3, qRound(cornerRadius() * 0.75)); }
int radBtn() { return qMax(3, qRound(cornerRadius() * 0.6)); }
int radPopup() { return qMax(4, cornerRadius()); }

int animMs(double factor = 1.0)
{
    const int speed = qBound(50, Store::i().num("animation_speed", 100), 250);
    return qMax(60, int(224.0 * 100.0 / speed * factor));
}

QString ago(double ts)
{
    const double d = qMax(0.0, QDateTime::currentSecsSinceEpoch() - ts);
    if (d < 60) return "now";
    if (d < 3600) return QString("%1 min ago").arg(int(d / 60));
    if (d < 86400) return QString("%1 h ago").arg(int(d / 3600));
    return QDateTime::fromSecsSinceEpoch(qint64(ts)).toString("MMM d");
}

struct BrightnessWorker
{
    QMutex lock;
    int target = -1;
    bool running = false;
    void push(int value)
    {
        {
            QMutexLocker l(&lock);
            target = value;
            if (running) return;
            running = true;
        }
        (void)QtConcurrent::run([this]() {
            for (;;) {
                int v;
                {
                    QMutexLocker l(&lock);
                    v = target;
                    target = -1;
                    if (v < 0) { running = false; return; }
                }
                Sys::setBrightness(v);
            }
        });
    }
};
BrightnessWorker g_brightness;

struct ShadeState { int radio = -1; Sys::WifiLink link; int brightness = -1; };
}

class QuickTile : public QWidget
{
public:
    QuickTile(bool clickable, std::function<void()> onClick) : m_clickable(clickable), m_click(std::move(onClick))
    {
        setFixedHeight(S(68));
        setMouseTracking(true);
        if (clickable) setCursor(Qt::PointingHandCursor);
    }
    void update(const QString &title, const QString &sub, bool active, std::function<QPixmap(int, const QColor &)> draw)
    {
        m_title = title; m_sub = sub; m_active = active; m_draw = std::move(draw);
        QWidget::update();
    }
protected:
    void enterEvent(QEnterEvent *) override { m_hover = true; QWidget::update(); }
    void leaveEvent(QEvent *) override { m_hover = false; QWidget::update(); }
    void mouseReleaseEvent(QMouseEvent *e) override
    {
        if (m_clickable && m_click && e->button() == Qt::LeftButton && rect().contains(e->position().toPoint())) m_click();
    }
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing);
        const QColor bg = m_active ? Theme::Accent : (m_hover && m_clickable ? Theme::BtnHover : Theme::HoverBg);
        const QColor fg = m_active ? Theme::AccentText : Theme::Text;
        const QColor sub = m_active ? Theme::AccentText : Theme::Muted;
        const double radius = S(radRow()) + S(6) * qBound(0.0, cornerRadius() / 14.0, 1.0);
        p.setPen(Qt::NoPen);
        p.setBrush(bg);
        p.drawRoundedRect(QRectF(rect()), radius, radius);
        const int size = S(26);
        const QRect icon(S(14), (height() - size) / 2, size, size);
        if (m_draw) p.drawPixmap(icon, m_draw(size, fg));
        const int x = S(14) + size + S(12), width = this->width() - x - S(10);
        QFont tf = uiFont(12, true), lf = uiFont(11);
        const int th = QFontMetrics(tf).height(), sh = QFontMetrics(lf).height();
        p.setFont(tf);
        p.setPen(fg);
        p.drawText(QRect(x, height() / 2 - th - 1, width, th), Qt::AlignLeft | Qt::AlignVCenter,
                   QFontMetrics(tf).elidedText(m_title, Qt::ElideRight, width));
        p.setFont(lf);
        p.setPen(sub);
        p.drawText(QRect(x, height() / 2 + 1, width, sh), Qt::AlignLeft | Qt::AlignVCenter,
                   QFontMetrics(lf).elidedText(m_sub, Qt::ElideRight, width));
    }
private:
    bool m_clickable, m_hover = false, m_active = false;
    std::function<void()> m_click;
    std::function<QPixmap(int, const QColor &)> m_draw;
    QString m_title, m_sub;
};

class PillSlider : public QWidget
{
public:
    PillSlider(std::function<QPixmap(int, const QColor &, int)> icon, std::function<void(int)> onChange,
               std::function<void()> onIcon = {})
        : m_icon(std::move(icon)), m_change(std::move(onChange)), m_onIcon(std::move(onIcon))
    {
        setFixedHeight(S(46));
        setCursor(Qt::PointingHandCursor);
    }
    int value() const { return m_value; }
    void setState(int value, int available, const QString &note)
    {
        if (value >= 0 && !m_dragging) m_value = qBound(0, value, 100);
        if (available >= 0) m_available = available != 0;
        if (!note.isNull()) m_note = note;
        update();
    }
protected:
    int fromX(double x) const { return int(qRound(clampD((x - height()) / qMax(1, width() - height()), 0.0, 1.0) * 100)); }
    void mousePressEvent(QMouseEvent *e) override
    {
        if (e->button() != Qt::LeftButton || !m_available) return;
        if (m_onIcon && e->position().x() < height()) { m_onIcon(); return; }
        m_dragging = true;
        set(fromX(e->position().x()));
    }
    void mouseMoveEvent(QMouseEvent *e) override { if (m_dragging) set(fromX(e->position().x())); }
    void mouseReleaseEvent(QMouseEvent *) override { m_dragging = false; }
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing);
        const double h = height(), w = width();
        QPainterPath path;
        const double f = qBound(0.0, cornerRadius() / 20.0, 1.0);
        path.addRoundedRect(QRectF(0, 0, w, h), h / 2 * f, h / 2 * f);
        p.fillPath(path, Theme::HoverBg);
        if (m_available) {
            p.save();
            p.setClipPath(path);
            p.fillRect(QRectF(0, 0, h + (w - h) * m_value / 100.0, h), Theme::Accent);
            p.restore();
        }
        const int box = int(h * 0.46);
        p.drawPixmap(QRect(int(h * 0.27), int(h * 0.27), box, box), m_icon(box, m_available ? Theme::AccentText : Theme::Muted, m_value));
        if (!m_available) {
            p.setFont(uiFont(11));
            p.setPen(Theme::Muted);
            p.drawText(QRectF(h, 0, w - h - h * 0.4, h), Qt::AlignRight | Qt::AlignVCenter, m_note);
        }
    }
private:
    void set(int v)
    {
        if (v == m_value) return;
        m_value = v;
        m_change(v);
        update();
    }
    std::function<QPixmap(int, const QColor &, int)> m_icon;
    std::function<void(int)> m_change;
    std::function<void()> m_onIcon;
    int m_value = 50;
    bool m_available = false, m_dragging = false;
    QString m_note = QString::fromUtf8("Loading\u2026");
};

class PullShade::Panel : public QWidget
{
public:
    Panel(QWidget *parent, PullShade *ctl) : QWidget(parent), m_ctl(ctl)
    {
        const int pad = S(18), width = S(PANEL_W);
        m_listH = int(clampD(screenGeo().height() * 0.28, S(120), S(260)));
        setFixedWidth(width);

        auto *root = new QVBoxLayout(this);
        root->setContentsMargins(pad, S(18), pad, S(26));
        root->setSpacing(S(12));

        m_time = new QLabel;
        m_time->setStyleSheet(QString("color:%1;background:transparent;%2").arg(Theme::Text.name(), fontCss(44, true)));
        m_date = new QLabel;
        m_date->setStyleSheet(QString("color:%1;background:transparent;%2").arg(Theme::Muted.name(), fontCss(12)));
        root->addWidget(m_time);
        root->addWidget(m_date);
        root->addSpacing(S(4));

        auto *tiles = new QHBoxLayout;
        tiles->setSpacing(S(10));
        m_wifiTile = new QuickTile(true, [this]() { toggleWifi(); });
        m_battTile = new QuickTile(true, [this]() { Sys::launch("ms-settings:batterysaver"); m_ctl->close(); });
        tiles->addWidget(m_wifiTile, 1);
        tiles->addWidget(m_battTile, 1);
        root->addLayout(tiles);

        m_bright = new PillSlider([](int px, const QColor &c, int) { return Icons::pixmap(Icons::Sun, px, c); },
                                  [](int v) { g_brightness.push(v); });
        m_volume = new PillSlider(
            [this](int px, const QColor &c, int v) { return Icons::pixmap(Icons::Speaker, px, c, v == 0 ? 0 : v < 50 ? 1 : 2, m_muted); },
            [this](int v) {
                Sys::setVolume(v);
                if (m_muted && v > 0) { Sys::setMute(false); m_muted = false; }
            },
            [this]() { const Sys::Volume vol = Sys::volume(); if (vol.ok) { Sys::setMute(!vol.muted); refreshFast(); } });
        root->addWidget(m_bright);
        root->addWidget(m_volume);
        root->addSpacing(S(4));

        auto *head = new QHBoxLayout;
        auto *title = new QLabel("Notifications");
        title->setStyleSheet(QString("color:%1;background:transparent;%2").arg(Theme::Text.name(), fontCss(13, true)));
        head->addWidget(title);
        head->addStretch(1);
        m_clear = new QPushButton("Clear all");
        m_clear->setCursor(Qt::PointingHandCursor);
        const int ch = QFontMetrics(uiFont(11)).height() + 2 * S(4);
        m_clear->setFixedHeight(ch);
        m_clear->setStyleSheet(QString("QPushButton{background:%1;color:%2;border:none;border-radius:%3px;padding:%4px %5px;%7}"
                                       "QPushButton:hover{background:%6}")
                                   .arg(Theme::Btn.name(), Theme::Text.name()).arg(S(radBtn())).arg(S(4)).arg(S(10)).arg(Theme::BtnHover.name(), fontCss(11)));
        connect(m_clear, &QPushButton::clicked, this, []() { Store::i().clearNotifications(); });
        head->addWidget(m_clear);
        root->addLayout(head);

        m_inner = new QWidget;
        m_inner->setFixedWidth(width - 2 * pad - S(10));
        m_list = new QVBoxLayout(m_inner);
        m_list->setContentsMargins(0, 0, 0, 0);
        m_list->setSpacing(S(6));
        m_scroll = new QScrollArea;
        m_scroll->setWidget(m_inner);
        m_scroll->setFixedHeight(m_listH);
        m_scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        m_scroll->setFrameShape(QFrame::NoFrame);
        m_scroll->setStyleSheet(QString("QScrollArea{background:transparent;border:none}QScrollArea>QWidget>QWidget{background:transparent}"
                                        "QScrollBar:vertical{background:transparent;width:%1px;margin:0}"
                                        "QScrollBar::handle:vertical{background:%2;border-radius:%3px;min-height:%4px}"
                                        "QScrollBar::add-line:vertical,QScrollBar::sub-line:vertical{height:0}"
                                        "QScrollBar::add-page:vertical,QScrollBar::sub-page:vertical{background:transparent}")
                                    .arg(S(6)).arg(Theme::Border.name()).arg(S(3)).arg(S(24)));
        root->addWidget(m_scroll);

        root->activate();
        setFixedHeight(sizeHint().height());
        refreshFast();
        refreshNotifications(true);
    }

    void applyState(const ShadeState &s)
    {
        m_radio = s.radio;
        m_link = s.link;
        m_haveLink = true;
        m_busy.clear();
        m_note.clear();
        if (s.brightness < 0) m_bright->setState(-1, 0, "Not supported on this display");
        else m_bright->setState(s.brightness, 1, QString());
        refreshFast();
    }

    void applyLink(const Sys::WifiLink &l) { m_link = l; m_haveLink = true; refreshFast(); }

    void refreshFast()
    {
        const Store &st = Store::i();
        const bool h24 = st.flag("clock_24h", false), secs = st.flag("clock_seconds", false);
        const QTime now = QTime::currentTime();
        m_time->setText(h24 ? now.toString(secs ? "HH:mm:ss" : "HH:mm")
                            : QString("%1:%2%3 %4").arg(now.hour() % 12 == 0 ? 12 : now.hour() % 12).arg(now.minute(), 2, 10, QChar('0'))
                                  .arg(secs ? QString(":%1").arg(now.second(), 2, 10, QChar('0')) : QString())
                                  .arg(now.hour() < 12 ? "AM" : "PM"));
        m_date->setText(QLocale::c().toString(QDate::currentDate(), "dddd, MMMM d"));

        const Sys::Battery b = Sys::battery();
        if (!b.present)
            m_battTile->update("Battery", "No battery", false, [](int px, const QColor &c) { return Icons::pixmap(Icons::Battery, px, c, 0, false); });
        else
            m_battTile->update(QString::number(b.percent) + "%", b.charging ? "Charging" : "On battery", b.charging,
                               [b](int px, const QColor &c) { return Icons::pixmap(Icons::Battery, px, c, b.percent, b.charging); });

        const bool haveSignal = m_haveLink && m_link.connected;
        const bool on = m_radio >= 0 ? m_radio == 1 : haveSignal;
        QString sub;
        if (!m_busy.isEmpty()) sub = m_busy;
        else if (!m_note.isEmpty()) sub = m_note;
        else if (m_radio == 0) sub = "Off";
        else if (haveSignal && !m_link.ssid.isEmpty()) sub = m_link.ssid;
        else if (haveSignal) sub = "Connected";
        else sub = m_radio == 1 ? "Not connected" : "Unknown";
        const int bars = !haveSignal ? 0 : m_link.signal >= 66 ? 3 : m_link.signal >= 33 ? 2 : 1;
        m_wifiTile->update("Wi-Fi", sub, on && m_busy.isEmpty(),
                           [bars, on](int px, const QColor &c) { return Icons::pixmap(Icons::Wifi, px, c, on ? qMax(1, bars) : 0); });

        const Sys::Volume v = Sys::volume();
        if (v.ok) { m_muted = v.muted; m_volume->setState(v.muted ? 0 : v.level, 1, QString()); }
        else m_volume->setState(-1, 0, "Unavailable");
    }

    void refreshNotifications(bool force = false)
    {
        const auto &items = Store::i().notifications();
        const QString key = QString("%1|%2|%3").arg(items.size()).arg(items.isEmpty() ? QString() : items.first().id).arg(QDateTime::currentSecsSinceEpoch() / 60);
        if (!force && key == m_notifKey) return;
        m_notifKey = key;
        Store::i().markSeen();
        clearLayout(m_list);
        m_clear->setVisible(!items.isEmpty());
        if (items.isEmpty()) {
            auto *empty = new QLabel("No notifications");
            empty->setAlignment(Qt::AlignCenter);
            empty->setFixedHeight(S(70));
            empty->setStyleSheet(QString("color:%1;background:transparent;%2").arg(Theme::Muted.name(), fontCss(12)));
            m_list->addWidget(empty);
            empty->show();
        } else {
            for (const Notif &n : items) {
                QWidget *card = makeCard(n);
                m_list->addWidget(card);
                card->show();
            }
        }
        m_list->addStretch(1);
        m_inner->adjustSize();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const double r = S(radPopup()) + S(10);
        p.setPen(QPen(Theme::Border, 1));
        p.setBrush(Theme::PopupBg);
        p.drawRoundedRect(QRectF(0.5, -r, width() - 1, height() + r - 0.5), r, r);
        const int gw = S(44), gh = S(4);
        p.setPen(Qt::NoPen);
        QColor grip = Theme::Muted;
        grip.setAlpha(150);
        p.setBrush(grip);
        p.drawRoundedRect(QRectF((width() - gw) / 2.0, height() - S(14), gw, gh), gh / 2.0, gh / 2.0);
    }
    void mousePressEvent(QMouseEvent *e) override
    {
        if (e->button() == Qt::LeftButton && m_ctl->state() == Open) {
            m_dragY = e->globalPosition().y();
            m_ctl->beginDragOpen();
        }
    }
    void mouseMoveEvent(QMouseEvent *e) override
    {
        if (m_dragY >= 0) m_ctl->setProgress(clampD(1.0 + (e->globalPosition().y() - m_dragY) / height(), 0.0, 1.0));
    }
    void mouseReleaseEvent(QMouseEvent *) override
    {
        if (m_dragY >= 0) { m_dragY = -1; m_ctl->endDrag(true); }
    }

private:
    QLabel *text(const QString &t, const QFont &f, const QColor &c, int width)
    {
        auto *l = new QLabel(t);
        l->setFont(f);
        l->setWordWrap(true);
        l->setFixedWidth(width);
        l->setAlignment(Qt::AlignLeft | Qt::AlignTop);
        l->setStyleSheet(QString("color:%1;background:transparent;font-size:%2px;font-weight:%3").arg(c.name()).arg(f.pixelSize()).arg(f.bold() ? "bold" : "normal"));
        const QRect r = QFontMetrics(f).boundingRect(0, 0, width, 10000, Qt::TextWordWrap, t);
        l->setFixedHeight(r.height() + 2);
        return l;
    }

    QWidget *makeCard(const Notif &n)
    {
        auto *card = new QWidget;
        card->setObjectName("nc");
        card->setStyleSheet(QString("#nc{background:%1;border-radius:%2px}").arg(Theme::HoverBg.name()).arg(S(radRow())));
        auto *v = new QVBoxLayout(card);
        v->setContentsMargins(S(10), S(6), S(6), S(9));
        v->setSpacing(S(2));
        auto *top = new QHBoxLayout;
        top->setSpacing(S(6));
        auto small = [](const QString &t) {
            auto *l = new QLabel(t);
            l->setStyleSheet(QString("color:%1;background:transparent;%2").arg(Theme::Muted.name(), fontCss(11)));
            return l;
        };
        top->addWidget(small(n.app.isEmpty() ? "Notification" : n.app), 1);
        top->addWidget(small(ago(n.ts)));
        auto *x = new QPushButton(QString::fromUtf8("\u00d7"));
        x->setFixedSize(S(22), S(22));
        x->setCursor(Qt::PointingHandCursor);
        x->setStyleSheet(QString("QPushButton{background:transparent;color:%1;border:none;border-radius:%2px;%5}"
                                 "QPushButton:hover{background:%3;color:%4}").arg(Theme::Muted.name()).arg(S(radBtn())).arg(Theme::BtnHover.name(), Theme::Text.name(), fontCss(12)));
        connect(x, &QPushButton::clicked, card, [id = n.id]() { Store::i().dismiss(id); });
        top->addWidget(x);
        v->addLayout(top);
        const int w = m_inner->width() - S(10 + 6 + 4);
        if (!n.title.isEmpty()) v->addWidget(text(n.title, uiFont(12, true), Theme::Text, w));
        if (!n.body.isEmpty()) v->addWidget(text(n.body, uiFont(11), n.title.isEmpty() ? Theme::Text : Theme::Muted, w));
        return card;
    }

    void toggleWifi()
    {
        if (!m_busy.isEmpty()) return;
        const bool nowOn = m_radio >= 0 ? m_radio == 1 : (m_haveLink && m_link.connected);
        const bool want = !nowOn;
        m_busy = want ? QString::fromUtf8("Turning on\u2026") : QString::fromUtf8("Turning off\u2026");
        m_note.clear();
        refreshFast();
        runAsync(this, [want]() { return Sys::setWifiRadio(want); }, [this, want](bool ok) {
            m_busy.clear();
            m_note = ok ? QString() : QString("Couldn't change");
            if (ok) m_radio = want ? 1 : 0;
            refreshFast();
            m_ctl->loadStateAsync();
        });
    }

    PullShade *m_ctl;
    QLabel *m_time, *m_date;
    QuickTile *m_wifiTile, *m_battTile;
    PillSlider *m_bright, *m_volume;
    QPushButton *m_clear;
    QWidget *m_inner;
    QVBoxLayout *m_list;
    QScrollArea *m_scroll;
    int m_listH = 200, m_radio = -1;
    double m_dragY = -1;
    bool m_muted = false, m_haveLink = false;
    Sys::WifiLink m_link;
    QString m_busy, m_note, m_notifKey;

    friend class PullShade;
};

class PullShade::Shade : public QWidget
{
public:
    explicit Shade(PullShade *ctl)
        : QWidget(nullptr, Qt::Tool | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint | Qt::NoDropShadowWindowHint), m_ctl(ctl)
    {
        setAttribute(Qt::WA_TranslucentBackground);
        setAttribute(Qt::WA_ShowWithoutActivating);
        setFocusPolicy(Qt::StrongFocus);
    }
    void prepare()
    {
        if (m_panel) m_panel->deleteLater();
        setGeometry(screenGeo());
        m_panel = new Panel(this, m_ctl);
        setProgress(0.0);
        m_panel->show();
    }
    int panelHeight() const { return m_panel ? m_panel->height() : 1; }
    double progress() const { return m_progress; }
    Panel *panel() const { return m_panel; }
    void setProgress(double p)
    {
        m_progress = clampD(p, 0.0, 1.0);
        if (m_panel) m_panel->move((width() - m_panel->width()) / 2, int(-m_panel->height() + m_progress * m_panel->height()));
        update();
    }
    void releasePanel()
    {
        if (m_panel) { m_panel->hide(); m_panel->deleteLater(); m_panel = nullptr; }
    }
    void takeFocus()
    {
        winapi::activateWindow(static_cast<unsigned long long>(winId()));
        activateWindow();
        setFocus();
    }
protected:
    void paintEvent(QPaintEvent *) override { QPainter(this).fillRect(rect(), QColor(0, 0, 0, int(DIM_ALPHA * m_progress))); }
    void mousePressEvent(QMouseEvent *e) override
    {
        if (m_panel && !m_panel->geometry().contains(e->position().toPoint())) m_ctl->close();
    }
    void keyPressEvent(QKeyEvent *e) override
    {
        if (e->key() == Qt::Key_Escape) m_ctl->close();
        else QWidget::keyPressEvent(e);
    }
private:
    PullShade *m_ctl;
    QPointer<Panel> m_panel;
    double m_progress = 0.0;
};

class PullShade::Hint : public QWidget
{
public:
    explicit Hint(PullShade *ctl)
        : QWidget(nullptr, Qt::Tool | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint | Qt::WindowDoesNotAcceptFocus |
                               Qt::WindowTransparentForInput | Qt::NoDropShadowWindowHint), m_ctl(ctl)
    {
        Q_UNUSED(m_ctl)
        setAttribute(Qt::WA_TranslucentBackground);
        setAttribute(Qt::WA_ShowWithoutActivating);
        setWindowOpacity(0.0);
    }
    void place()
    {
        const QRect g = screenGeo();
        const int w = S(HINT_W + 12), h = S(HINT_H + 6);
        setGeometry(g.x() + (g.width() - w) / 2, g.y() + S(HINT_TOP) - S(3), w, h);
    }
    void setHot(bool hot) { if (hot != m_hot) { m_hot = hot; update(); } }
    void fade(bool show)
    {
        if (m_anim) m_anim->stop();
        if (show) {
            place();
            if (!isVisible()) { setWindowOpacity(0.0); QWidget::show(); }
        } else if (!isVisible()) {
            return;
        }
        auto *a = new QVariantAnimation(this);
        a->setStartValue(double(windowOpacity()));
        a->setEndValue(show ? 1.0 : 0.0);
        a->setDuration(animMs());
        connect(a, &QVariantAnimation::valueChanged, this, [this](const QVariant &v) { setWindowOpacity(v.toDouble()); });
        if (!show) connect(a, &QVariantAnimation::finished, this, [this, a]() { if (m_anim == a && windowOpacity() < 0.05) hide(); });
        m_anim = a;
        a->start();
    }
protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const double w = S(HINT_W + (m_hot ? 8 : 0)), h = S(HINT_H + (m_hot ? 2 : 0));
        const QRectF r((width() - w) / 2, (height() - h) / 2, w, h);
        QColor outline = Theme::PopupBg;
        outline.setAlpha(110);
        p.setPen(QPen(outline, 1));
        QColor fill = m_hot ? Theme::Accent : Theme::Muted;
        fill.setAlpha(m_hot ? 255 : 210);
        p.setBrush(fill);
        p.drawRoundedRect(r, h / 2, h / 2);
    }
private:
    PullShade *m_ctl;
    bool m_hot = false;
    QPointer<QVariantAnimation> m_anim;
};

class PullShade::Strip : public QWidget
{
public:
    explicit Strip(PullShade *ctl)
        : QWidget(nullptr, Qt::Tool | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint | Qt::WindowDoesNotAcceptFocus |
                               Qt::NoDropShadowWindowHint), m_ctl(ctl)
    {
        setAttribute(Qt::WA_TranslucentBackground);
        setAttribute(Qt::WA_ShowWithoutActivating);
        setCursor(Qt::OpenHandCursor);
    }
    void place()
    {
        const QRect g = screenGeo();
        const int w = S(HINT_W + 2 * GRAB_PAD_X), h = S(HINT_TOP + HINT_H + GRAB_PAD_BOTTOM);
        setGeometry(g.x() + (g.width() - w) / 2, g.y(), w, h);
    }
protected:
    void paintEvent(QPaintEvent *) override { QPainter(this).fillRect(rect(), QColor(0, 0, 0, 1)); }
    void enterEvent(QEnterEvent *) override { m_ctl->hintHot(true); }
    void leaveEvent(QEvent *) override { m_ctl->hintHot(false); }
    void mousePressEvent(QMouseEvent *e) override
    {
        if (e->button() == Qt::LeftButton && m_ctl->beginDragClosed()) {
            m_pressY = e->globalPosition().y();
            setCursor(Qt::ClosedHandCursor);
            grabMouse();
        }
    }
    void mouseMoveEvent(QMouseEvent *e) override
    {
        if (m_pressY >= 0) m_ctl->setProgress(clampD((e->globalPosition().y() - m_pressY) / m_ctl->panelHeight(), 0.0, 1.0));
    }
    void mouseReleaseEvent(QMouseEvent *) override
    {
        if (m_pressY >= 0) {
            m_pressY = -1;
            releaseMouse();
            setCursor(Qt::OpenHandCursor);
            m_ctl->endDrag(false);
        }
    }
private:
    PullShade *m_ctl;
    double m_pressY = -1;
};

PullShade::PullShade(QObject *parent) : QObject(parent)
{
    m_timer.setInterval(TICK_MS);
    connect(&m_timer, &QTimer::timeout, this, &PullShade::tick);
    m_guard.setInterval(2000);
    connect(&m_guard, &QTimer::timeout, this, &PullShade::keepStripOnTop);
}

PullShade::~PullShade()
{
    disable();
}

QWidget *PullShade::shadeWindow() const { return m_shade; }
int PullShade::panelHeight() const { return m_shade ? m_shade->panelHeight() : 1; }

void PullShade::configure()
{
    const Store &s = Store::i();
    const bool want = s.flag("pull_shade", false);
    if (want && !m_enabled) enable();
    else if (!want && m_enabled) disable();
    if (m_enabled) {
        setHint(s.flag("pull_shade_hint", true));
        m_hideFs = s.flag("pull_shade_hide_fullscreen", false);
        applyFullscreen();
    }
}

void PullShade::enable()
{
    m_enabled = true;
    m_strip = new Strip(this);
    m_strip->place();
    m_strip->show();
    m_shade = new Shade(this);
    m_guard.start();
}

void PullShade::disable()
{
    m_enabled = false;
    m_guard.stop();
    m_suppressed = false;
    m_timer.stop();
    if (m_anim) { m_anim->stop(); m_anim->deleteLater(); m_anim = nullptr; }
    if (m_shade) { m_shade->releasePanel(); m_shade->hide(); m_shade->deleteLater(); }
    if (m_strip) { m_strip->hide(); m_strip->deleteLater(); }
    if (m_hint) { m_hint->hide(); m_hint->deleteLater(); m_hint = nullptr; }
    m_state = Closed;
}

void PullShade::stop() { disable(); }

void PullShade::setFullscreen(bool full)
{
    m_fullscreen = full;
    applyFullscreen();
}

void PullShade::applyFullscreen()
{
    const bool full = m_hideFs && m_fullscreen;
    if (full && m_state != Closed) return;
    setSuppressed(full);
}

void PullShade::setSuppressed(bool flag)
{
    if (flag == m_suppressed || !m_enabled) return;
    m_suppressed = flag;
    if (m_strip) {
        if (flag) m_strip->hide();
        else { m_strip->place(); m_strip->show(); m_strip->raise(); }
    }
    syncHint();
}

void PullShade::keepStripOnTop()
{
    if (m_strip && m_state == Closed && !m_suppressed) {
        m_strip->place();
        m_strip->raise();
        if (m_hint && m_hint->isVisible()) { m_hint->place(); m_hint->raise(); }
    }
}

void PullShade::setHint(bool wanted)
{
    if (wanted && !m_hint) m_hint = new Hint(this);
    else if (!wanted && m_hint) { m_hint->hide(); m_hint->deleteLater(); m_hint = nullptr; }
    syncHint();
}

void PullShade::syncHint()
{
    if (m_hint) m_hint->fade(m_enabled && m_state == Closed && !m_suppressed);
}

void PullShade::hintHot(bool hot)
{
    if (m_hint) m_hint->setHot(hot && m_state == Closed);
}

bool PullShade::beginDragClosed()
{
    if (!m_enabled || m_state != Closed || !m_shade) return false;
    m_state = Dragging;
    syncHint();
    if (closeFlyouts) closeFlyouts();
    m_shade->prepare();
    m_shade->show();
    m_shade->raise();
    loadStateAsync();
    m_ticks = 0;
    m_timer.start();
    return true;
}

void PullShade::beginDragOpen()
{
    if (m_state == Open) m_state = Dragging;
}

void PullShade::setProgress(double p)
{
    if (m_shade && m_state == Dragging) m_shade->setProgress(p);
}

void PullShade::endDrag(bool fromOpen)
{
    if (!m_shade) return;
    animateTo(m_shade->progress() >= (fromOpen ? KEEP_OPEN_AT : OPEN_AT) ? 1.0 : 0.0);
}

void PullShade::close()
{
    if (m_shade && (m_state == Open || m_state == Dragging)) animateTo(0.0);
}

void PullShade::animateTo(double target)
{
    m_state = Animating;
    if (m_anim) { m_anim->stop(); m_anim->deleteLater(); }
    const double start = m_shade->progress();
    m_anim = new QVariantAnimation(this);
    m_anim->setStartValue(start);
    m_anim->setEndValue(target);
    m_anim->setDuration(animMs(1.8 * qMax(0.25, qAbs(target - start))));
    m_anim->setEasingCurve(QEasingCurve::OutCubic);
    connect(m_anim, &QVariantAnimation::valueChanged, this, [this](const QVariant &v) { if (m_shade) m_shade->setProgress(v.toDouble()); });
    connect(m_anim, &QVariantAnimation::finished, this, [this, target]() { settled(target); });
    m_anim->start();
}

void PullShade::settled(double target)
{
    if (!m_shade) return;
    m_shade->setProgress(target);
    if (target >= 1.0) {
        m_state = Open;
        m_shade->takeFocus();
    } else {
        m_timer.stop();
        m_shade->releasePanel();
        m_shade->hide();
        m_state = Closed;
        if (m_strip) m_strip->raise();
        applyFullscreen();
        syncHint();
    }
}

void PullShade::loadStateAsync()
{
    runAsync(this, []() {
        ShadeState s;
        s.radio = Sys::wifiRadioState();
        s.link = Sys::wifiLink();
        s.brightness = Sys::getBrightness();
        return s;
    }, [this](ShadeState s) {
        if (m_shade && m_shade->panel()) m_shade->panel()->applyState(s);
    });
}

void PullShade::tick()
{
    Panel *panel = m_shade ? m_shade->panel() : nullptr;
    if (!panel) return;
    ++m_ticks;
    if (m_ticks % 4 == 0) panel->refreshFast();
    if (m_ticks % 8 == 0)
        runAsync(this, []() { return Sys::wifiLink(); }, [this](Sys::WifiLink l) {
            if (m_shade && m_shade->panel()) m_shade->panel()->applyLink(l);
        });
    panel->refreshNotifications();
}

void PullShade::openForTest()
{
    if (!m_enabled || !m_shade) return;
    m_state = Dragging;
    m_shade->prepare();
    m_shade->show();
    m_shade->setProgress(1.0);
    m_state = Open;
    loadStateAsync();
    m_ticks = 0;
    m_timer.start();
}
