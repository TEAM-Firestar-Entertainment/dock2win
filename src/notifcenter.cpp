#include "notifcenter.h"
#include "metrics.h"
#include "nativebanner.h"
#include "notifwatch.h"
#include "store.h"
#include "theme.h"

#include <QApplication>
#include <QEnterEvent>
#include <QWidget>
#include <QDateTime>
#include <QEasingCurve>
#include <QFontMetrics>
#include <QGuiApplication>
#include <QMouseEvent>
#include <QPainter>
#include <QParallelAnimationGroup>
#include <QPropertyAnimation>
#include <QScreen>
#include <QTimer>

namespace {
constexpr int CARD_W = 340, TOP_GAP = 14, STACK_GAP = 10, MAX_VISIBLE = 5, MAX_TITLE_LINES = 2, MAX_BODY_LINES = 3;

int animMs(double factor = 1.0)
{
    const int speed = qBound(50, Store::i().num("animation_speed", 100), 250);
    return qMax(1, int(220.0 * 100.0 / speed * factor));
}
}

class ToastPopup : public QWidget
{
public:
    ToastPopup(NotificationCenter *center, const QString &app, const QString &title, const QString &body)
        : QWidget(nullptr, Qt::Tool | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint | Qt::WindowDoesNotAcceptFocus |
                               Qt::NoDropShadowWindowHint),
          m_center(center), m_key(app + "\x1f" + title + "\x1f" + body)
    {
        setAttribute(Qt::WA_TranslucentBackground);
        setAttribute(Qt::WA_ShowWithoutActivating);
        setCursor(Qt::PointingHandCursor);
        ensurePolished();

        m_pad = S(14); m_badge = S(38); m_gap = S(12);
        m_textW = S(CARD_W) - 2 * m_pad - m_badge - m_gap;
        m_flags = int(Qt::AlignLeft | Qt::AlignTop | Qt::TextWordWrap);

        QFont label = font(), head = font(), menu = font();
        label.setPixelSize(S(11));
        head.setPixelSize(S(13)); head.setBold(true);
        menu.setPixelSize(S(12));

        if (center->showApp() && !app.isEmpty())
            m_blocks.append({app, label, Theme::Muted, QFontMetrics(label).height()});
        if (center->showTitle() && !title.isEmpty())
            m_blocks.append({title, head, Theme::Text, heightOf(head, title, MAX_TITLE_LINES)});
        if (center->showBody() && !body.isEmpty())
            m_blocks.append({body, menu, Theme::Muted, heightOf(menu, body, MAX_BODY_LINES)});
        m_spacing = S(3);
        int textH = 0;
        for (const Block &b : std::as_const(m_blocks)) textH += b.h;
        textH += m_spacing * qMax(0, int(m_blocks.size()) - 1);
        m_textH = textH;
        const int h = qMax(m_badge, textH) + 2 * m_pad;
        setFixedSize(S(CARD_W), h);
        m_badgeY = textH > m_badge ? m_pad : (h - m_badge) / 2;
        m_textY = (h - textH) / 2;
        m_letter = (app.isEmpty() ? QString("?") : app.left(1).toUpper());

        m_timer.setSingleShot(true);
        connect(&m_timer, &QTimer::timeout, this, [this]() { m_center->dismiss(this); });
    }

    QString key() const { return m_key; }
    bool closing() const { return m_closing; }

    void restart() { m_timer.start(m_center->seconds() * 1000); }

    void appear(const QPoint &target)
    {
        setWindowOpacity(0.0);
        move(target.x(), target.y() - S(18));
        show();
        raise();
        auto *grp = new QParallelAnimationGroup(this);
        auto *pos = new QPropertyAnimation(this, "pos");
        pos->setDuration(animMs(1.4));
        pos->setEndValue(target);
        pos->setEasingCurve(QEasingCurve::OutCubic);
        auto *fade = new QPropertyAnimation(this, "windowOpacity");
        fade->setDuration(animMs());
        fade->setEndValue(1.0);
        grp->addAnimation(pos);
        grp->addAnimation(fade);
        grp->start(QAbstractAnimation::DeleteWhenStopped);
        restart();
    }

    void glideTo(const QPoint &target)
    {
        auto *a = new QPropertyAnimation(this, "pos", this);
        a->setDuration(animMs(1.2));
        a->setEndValue(target);
        a->setEasingCurve(QEasingCurve::OutCubic);
        a->start(QAbstractAnimation::DeleteWhenStopped);
    }

    void disappear(std::function<void()> done)
    {
        m_closing = true;
        m_timer.stop();
        auto *grp = new QParallelAnimationGroup(this);
        auto *pos = new QPropertyAnimation(this, "pos");
        pos->setDuration(animMs());
        pos->setEndValue(this->pos() - QPoint(0, S(14)));
        pos->setEasingCurve(QEasingCurve::InCubic);
        auto *fade = new QPropertyAnimation(this, "windowOpacity");
        fade->setDuration(animMs());
        fade->setEndValue(0.0);
        grp->addAnimation(pos);
        grp->addAnimation(fade);
        connect(grp, &QParallelAnimationGroup::finished, this, std::move(done));
        grp->start(QAbstractAnimation::DeleteWhenStopped);
    }

    void kill()
    {
        m_timer.stop();
        close();
        deleteLater();
    }

protected:
    void enterEvent(QEnterEvent *) override { m_timer.stop(); }
    void leaveEvent(QEvent *) override { if (!m_closing) restart(); }
    void mouseReleaseEvent(QMouseEvent *) override { m_center->dismiss(this); }

    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing);
        p.setPen(QPen(Theme::Border, 1));
        p.setBrush(Theme::PopupBg);
        const int cr = qBound(0, Store::i().num("corner_radius", 14), 20);
        p.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), S(qMax(4, cr)), S(qMax(4, cr)));

        p.setPen(Qt::NoPen);
        p.setBrush(Theme::IconBg);
        const QRect b(m_pad, m_badgeY, m_badge, m_badge);
        p.drawEllipse(b);
        QFont lf = font();
        lf.setPixelSize(int(m_badge * 0.48));
        lf.setBold(true);
        p.setFont(lf);
        p.setPen(Theme::Text);
        p.drawText(b, Qt::AlignCenter, m_letter);

        int x = m_pad + m_badge + m_gap, y = m_textY;
        for (const Block &blk : std::as_const(m_blocks)) {
            p.setFont(blk.font);
            p.setPen(blk.color);
            p.drawText(QRect(x, y, m_textW, blk.h), m_flags, blk.text);
            y += blk.h + m_spacing;
        }
    }

private:
    struct Block { QString text; QFont font; QColor color; int h; };

    int heightOf(const QFont &f, const QString &text, int maxLines) const
    {
        const QFontMetrics fm(f);
        const QRect r = fm.boundingRect(QRect(0, 0, m_textW, 10000), m_flags, text);
        return qMin(r.height(), fm.lineSpacing() * maxLines);
    }

    NotificationCenter *m_center;
    QString m_key, m_letter;
    QList<Block> m_blocks;
    QTimer m_timer;
    int m_pad = 0, m_badge = 0, m_gap = 0, m_textW = 0, m_flags = 0, m_spacing = 0, m_textH = 0, m_badgeY = 0, m_textY = 0;
    bool m_closing = false;
};

NotificationCenter::NotificationCenter(QObject *parent)
    : QObject(parent), m_watcher(new NotifWatcher(this)), m_native(new NativeBanner(this))
{
    connect(m_watcher, &NotifWatcher::toast, this, &NotificationCenter::onToast);
    connect(m_native, &NativeBanner::name, this, [this](const QString &aumid, const QString &display) { m_names.insert(aumid, display); });
    connect(m_native, &NativeBanner::accessDenied, this, [this](const QString &) {
        if (m_warnedAccess) return;
        m_warnedAccess = true;
        Store::i().post("Dock2Win", "Notification access is off",
                        "To hide Windows' banner, allow notification access in Settings > Privacy & security > Notifications.");
    });
    m_pump.setInterval(100);
    connect(&m_pump, &QTimer::timeout, this, &NotificationCenter::pump);
}

void NotificationCenter::startNative()
{
    m_native->start(m_hideNative, Store::i().dataDir() + "/notif_listener.ps1");
}

NotificationCenter::~NotificationCenter()
{
    m_watcher->stop();
    for (ToastPopup *p : std::as_const(m_popups)) p->kill();
}

QString NotificationCenter::prettyApp(const QString &aumid)
{
    if (aumid.isEmpty())
        return "Unknown app";
    QString s = aumid.split('!').first();
    s.replace('\\', '/');
    s = s.split('/').last();
    if (s.endsWith(".exe", Qt::CaseInsensitive)) s.chop(4);
    s = s.split('_').first();
    const QStringList parts = s.split('.', Qt::SkipEmptyParts);
    return parts.isEmpty() ? aumid : parts.last();
}

QString NotificationCenter::appName(const QString &aumid) const
{
    if (m_names.contains(aumid))
        return m_names.value(aumid);
    const QString want = "shell:appsfolder\\" + aumid.toLower();
    for (const Sys::AppEntry &a : Store::i().apps)
        if (a.launch.toLower() == want)
            return a.name;
    return prettyApp(aumid);
}

void NotificationCenter::configure()
{
    const Store &s = Store::i();
    m_seconds = qBound(2, s.num("notif_seconds", 5), 15);
    m_showApp = s.flag("notif_show_app", true);
    m_showTitle = s.flag("notif_show_title", true);
    m_showBody = s.flag("notif_show_body", true);

    const qint64 test = qint64(s.settings().value("notif_test").toDouble());
    if (m_testSeen < 0) m_testSeen = test;
    else if (test != m_testSeen) { m_testSeen = test; showTest(); }

    const bool hide = s.flag("notif_hide_native", true);
    const bool want = s.flag("notifications", false);
    if (want && !m_enabled) {
        m_enabled = true;
        m_hideNative = hide;
        Store::i().reloadApps();
        m_watcher->start();
        startNative();
    } else if (!want && m_enabled) {
        m_enabled = false;
        m_watcher->stop();
        m_native->stop();
        m_pending.clear();
        m_pump.stop();
        for (ToastPopup *p : QList<ToastPopup *>(m_popups)) dismiss(p);
    } else if (want && hide != m_hideNative) {
        m_hideNative = hide;
        startNative();
    }
}

void NotificationCenter::onToast(const QString &aumid, const QString &title, const QString &body)
{
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    const QString key = title + "\x1f" + body;
    if (now - m_recent.value(key, 0) < 4000)
        return;
    m_recent.insert(key, now);
    if (m_native->running() && !m_names.contains(aumid)) {
        m_pending.append({aumid, title, body, now});
        m_pump.start();
        return;
    }
    notify(appName(aumid), title, body);
}

void NotificationCenter::pump()
{
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    for (int i = 0; i < m_pending.size();) {
        const Pending p = m_pending[i];
        if (m_names.contains(p.aumid) || now - p.at > 900) {
            m_pending.removeAt(i);
            notify(appName(p.aumid), p.title, p.body);
        } else {
            ++i;
        }
    }
    if (m_pending.isEmpty())
        m_pump.stop();
}

void NotificationCenter::showTest()
{
    notify("Dock2Win", "Test notification", "This is how your notifications will look.");
}

QPoint NotificationCenter::target(int index) const
{
    const QRect geo = QGuiApplication::primaryScreen()->geometry();
    int y = geo.top() + S(TOP_GAP);
    if (m_topInset) y = qMax(y, geo.top() + m_topInset() + S(10));
    for (int i = 0; i < index; ++i)
        y += m_popups[i]->height() + S(STACK_GAP);
    return QPoint(geo.left() + (geo.width() - m_popups[index]->width()) / 2, y);
}

void NotificationCenter::notify(const QString &app, const QString &title, const QString &body)
{
    Store::i().post(app, title, body);
    const QString key = app + "\x1f" + title + "\x1f" + body;
    for (ToastPopup *p : std::as_const(m_popups))
        if (p->key() == key && !p->closing()) { p->restart(); return; }
    if (m_popups.size() >= MAX_VISIBLE)
        dismiss(m_popups.first());
    auto *popup = new ToastPopup(this, app, title, body);
    m_popups.append(popup);
    popup->appear(target(m_popups.size() - 1));
}

void NotificationCenter::dismiss(ToastPopup *p)
{
    if (!p || p->closing() || !m_popups.contains(p))
        return;
    m_popups.removeOne(p);
    p->disappear([p]() { p->close(); p->deleteLater(); });
    for (int i = 0; i < m_popups.size(); ++i)
        m_popups[i]->glideTo(target(i));
}
