#include "flyouts.h"
#include "icons.h"
#include "store.h"
#include "theme.h"
#include "widgets.h"

#include <QDateTime>
#include <QFileInfo>
#include <QGraphicsDropShadowEffect>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QHideEvent>
#include <QLineEdit>
#include <QPropertyAnimation>
#include <QPushButton>
#include <QScreen>
#include <QScrollArea>
#include <QShowEvent>
#include <QSlider>
#include <QVBoxLayout>

static const QString kDot = QString::fromUtf8("  \u00b7  ");

static int g_flyoutRoom = 0;
void setFlyoutRoom(int px) { g_flyoutRoom = px; }

static int maxScrollHeight(int limit)
{
    const QScreen *s = QGuiApplication::primaryScreen();
    const int room = g_flyoutRoom > 0 ? g_flyoutRoom - 170 : (s ? s->availableGeometry().height() - 170 : limit);
    return qMax(160, qMin(limit, room));
}

Flyout::Flyout(QWidget *parent) : QFrame(parent)
{
    setObjectName("Flyout");
    m_body = new QVBoxLayout(this);
    m_body->setContentsMargins(14, 12, 14, 12);
    m_body->setSpacing(0);
    auto *shadow = new QGraphicsDropShadowEffect(this);
    shadow->setBlurRadius(48);
    shadow->setOffset(0, 10);
    shadow->setColor(QColor(0, 0, 0, 150));
    setGraphicsEffect(shadow);
    connect(this, &Flyout::sizeChanged, this, [this]() { adjustSize(); });
}

Popup::Popup(Flyout *content) : QWidget(nullptr, Qt::Popup | Qt::FramelessWindowHint | Qt::NoDropShadowWindowHint),
    m_content(content)
{
    setAttribute(Qt::WA_TranslucentBackground);
    setAttribute(Qt::WA_DeleteOnClose);
    auto *lay = new QVBoxLayout(this);
    lay->setContentsMargins(Margin, Margin, Margin, Margin);
    lay->addWidget(content);
    connect(content, &Flyout::sizeChanged, this, &Popup::place);
    connect(content, &Flyout::closeRequested, this, &QWidget::close);
}

void Popup::openAt(const QRect &anchorGlobal, Qt::Alignment align, int gap, Qt::Orientation barOrientation)
{
    m_orient = barOrientation;
    m_anchor = anchorGlobal;
    m_align = align;
    m_gap = gap;
    place();
    setWindowOpacity(0.0);
    show();
    auto *a = new QPropertyAnimation(this, "windowOpacity", this);
    a->setDuration(130);
    a->setStartValue(0.0);
    a->setEndValue(1.0);
    a->start(QAbstractAnimation::DeleteWhenStopped);
}

void Popup::place()
{
    m_content->adjustSize();
    layout()->activate();
    const QSize want = m_content->sizeHint().expandedTo(m_content->minimumSizeHint());
    const int w = want.width(), h = want.height();
    resize(w + 2 * Margin, h + 2 * Margin);

    const QScreen *scr = QGuiApplication::screenAt(m_anchor.center());
    if (!scr) scr = QGuiApplication::primaryScreen();
    const QRect geo = scr->geometry();
    if (m_orient == Qt::Vertical) {
        const bool leftSide = m_anchor.center().x() < geo.center().x();
        const int px = leftSide ? m_anchor.right() + 1 + m_gap : m_anchor.left() - m_gap - w;
        const int py = qBound(geo.top() + 10, m_anchor.center().y() - h / 2, geo.bottom() - h - 10);
        move(px - Margin, py - Margin);
        return;
    }
    const bool above = m_anchor.center().y() > geo.center().y();

    int x = m_anchor.left();
    if (m_align & Qt::AlignRight)        x = m_anchor.right() + 1 - w;
    else if (m_align & Qt::AlignHCenter) x = m_anchor.left() + (m_anchor.width() - w) / 2;
    x = qBound(geo.left() + 10, x, geo.right() - w - 10);
    const int y = above ? m_anchor.top() - m_gap - h : m_anchor.bottom() + 1 + m_gap;
    move(x - Margin, y - Margin);
}

void Popup::hideEvent(QHideEvent *e)
{
    QWidget::hideEvent(e);
    emit closed();
}

Tip::Tip(const QString &text, QWidget *parent, bool shadow) : QLabel(text, parent)
{
    setObjectName("Tip");
    setAttribute(Qt::WA_TransparentForMouseEvents);
    if (shadow) {
        auto *fx = new QGraphicsDropShadowEffect(this);
        fx->setBlurRadius(20);
        fx->setOffset(0, 4);
        fx->setColor(QColor(0, 0, 0, 120));
        setGraphicsEffect(fx);
    }
}

TrayFlyout::TrayFlyout(QWidget *parent) : Flyout(parent)
{
    m_body->setContentsMargins(14, 12, 6, 12);

    m_inner = new QWidget;
    m_inner->setFixedWidth(300);
    auto *lay = new QVBoxLayout(m_inner);
    lay->setContentsMargins(0, 0, 0, 0);
    lay->setSpacing(0);

    {
        const Sys::Volume v = Sys::volume();
        m_vol = v.level;
        m_muted = v.muted;
        auto *row = new QWidget;
        auto *h = new QHBoxLayout(row);
        h->setContentsMargins(0, 0, 0, 0);
        h->setSpacing(8);
        m_mute = new Tile(QIcon(), 20, QSize(36, 36));
        m_slider = new QSlider(Qt::Horizontal);
        m_slider->setRange(0, 100);
        m_slider->setValue(m_vol);
        m_slider->setCursor(Qt::PointingHandCursor);
        m_pct = makeLabel("", nullptr, Qt::AlignRight);
        m_pct->setFixedWidth(52);
        h->addWidget(m_mute);
        h->addWidget(m_slider, 1);
        h->addWidget(m_pct);
        lay->addWidget(row);
        row->setEnabled(v.ok);

        auto show = [this]() {
            const int bucket = m_vol == 0 ? 0 : m_vol < 50 ? 1 : 2;
            m_mute->setIcon(Icons::icon(Icons::Speaker, 20, Theme::Text, bucket, m_muted));
            m_pct->setText(m_muted ? "Muted" : QString("%1%").arg(m_vol));
        };
        show();
        connect(m_mute, &QToolButton::clicked, this, [this, show]() {
            m_muted = !m_muted;
            Sys::setMute(m_muted);
            show();
        });
        connect(m_slider, &QSlider::valueChanged, this, [this, show](int value) {
            m_vol = value;
            Sys::setVolume(value);
            if (m_muted && value > 0) { m_muted = false; Sys::setMute(false); }
            show();
        });
    }
    addDivider(lay);

    {
        auto *head = new QWidget;
        auto *h = new QHBoxLayout(head);
        h->setContentsMargins(0, 0, 0, 0);
        h->setSpacing(6);
        h->addWidget(makeLabel("Wi-Fi", "Head"));
        h->addStretch(1);
        m_disc = smallButton("Disconnect");
        m_disc->hide();
        h->addWidget(m_disc);
        auto *refresh = smallButton("Refresh");
        h->addWidget(refresh);
        lay->addWidget(head);
        m_status = makeLabel("Scanning...", "Muted");
        lay->addWidget(m_status);
        lay->addSpacing(6);

        m_wifiList = new QVBoxLayout;
        m_wifiList->setContentsMargins(0, 0, 0, 0);
        m_wifiList->setSpacing(1);
        lay->addLayout(m_wifiList);

        m_pw = new QFrame;
        m_pw->setObjectName("PwBox");
        auto *pv = new QVBoxLayout(m_pw);
        pv->setContentsMargins(10, 8, 10, 8);
        pv->setSpacing(6);
        m_pwLabel = makeLabel("", nullptr);
        pv->addWidget(m_pwLabel);
        auto *pr = new QHBoxLayout;
        pr->setSpacing(6);
        m_pwEdit = new QLineEdit;
        m_pwEdit->setObjectName("Field");
        m_pwEdit->setEchoMode(QLineEdit::Password);
        m_pwEdit->setFixedHeight(32);
        pr->addWidget(m_pwEdit, 1);
        auto *join = smallButton("Join", true, 60, 32);
        pr->addWidget(join);
        pv->addLayout(pr);
        m_pw->hide();
        lay->addSpacing(6);
        lay->addWidget(m_pw);

        connect(refresh, &QPushButton::clicked, this, &TrayFlyout::scan);
        connect(m_disc, &QPushButton::clicked, this, [this]() {
            m_status->setText("Disconnecting...");
            runAsync(this, []() { Sys::wifiDisconnect(); return 0; }, [this](int) { scan(); });
        });
        auto submit = [this]() {
            if (m_pwEdit->text().isEmpty()) return;
            const QString pw = m_pwEdit->text();
            m_pw->hide();
            connectTo(m_pwNet, pw);
            fit();
        };
        connect(join, &QPushButton::clicked, this, submit);
        connect(m_pwEdit, &QLineEdit::returnPressed, this, submit);
    }
    addDivider(lay);

    {
        auto *head = new QWidget;
        auto *h = new QHBoxLayout(head);
        h->setContentsMargins(0, 0, 0, 0);
        h->addWidget(makeLabel("Battery", "Head"));
        h->addStretch(1);
        m_batt = makeLabel("", "MutedMenu", Qt::AlignRight);
        h->addWidget(m_batt);
        lay->addWidget(head);
        lay->addSpacing(4);
        m_planLabel = makeLabel("Power plan", "Muted");
        m_planLabel->hide();
        lay->addWidget(m_planLabel);
        lay->addSpacing(4);
        m_planList = new QVBoxLayout;
        m_planList->setContentsMargins(0, 0, 0, 0);
        m_planList->setSpacing(1);
        lay->addLayout(m_planList);
    }

    m_scroll = scrollWrap(m_inner, maxScrollHeight(520));
    m_body->addWidget(m_scroll);
    refreshLive();
    adjustSize();

    m_live.setInterval(700);
    connect(&m_live, &QTimer::timeout, this, &TrayFlyout::refreshLive);
    scan();
    runAsync(this, []() { return Sys::powerPlans(); }, [this](QList<Sys::PowerPlan> p) {
        m_plans = p;
        showPlans();
    });
}

void TrayFlyout::showEvent(QShowEvent *e)
{
    Flyout::showEvent(e);
    m_live.start();
}

void TrayFlyout::hideEvent(QHideEvent *e)
{
    Flyout::hideEvent(e);
    m_live.stop();
}

void TrayFlyout::fit()
{
    m_inner->layout()->activate();
    m_scroll->setFixedHeight(qMin(m_inner->sizeHint().height() + 2, maxScrollHeight(520)));
    emit sizeChanged();
}

void TrayFlyout::refreshLive()
{
    if (!m_slider->isSliderDown()) {
        const Sys::Volume v = Sys::volume();
        if (v.ok && (v.level != m_vol || v.muted != m_muted)) {
            m_vol = v.level;
            m_muted = v.muted;
            m_slider->blockSignals(true);
            m_slider->setValue(m_vol);
            m_slider->blockSignals(false);
            const int bucket = m_vol == 0 ? 0 : m_vol < 50 ? 1 : 2;
            m_mute->setIcon(Icons::icon(Icons::Speaker, 20, Theme::Text, bucket, m_muted));
            m_pct->setText(m_muted ? "Muted" : QString("%1%").arg(m_vol));
        }
    }
    const Sys::Battery b = Sys::battery();
    m_batt->setText(!b.present ? "No battery"
                    : b.charging ? QString::number(b.percent) + "%" + kDot + "Charging"
                                 : QString::number(b.percent) + "%");
}

void TrayFlyout::scan()
{
    m_pw->hide();
    if (m_wifiList->count() == 0)
        m_status->setText("Scanning...");
    runAsync(this, []() { return Sys::wifiScan(); }, [this](Sys::WifiState st) {
        m_wifi = st;
        showNetworks();
    });
}

void TrayFlyout::showNetworks()
{
    clearLayout(m_wifiList);
    if (!m_wifi.ok) {
        m_status->setText("Couldn't read Wi-Fi networks.");
        m_disc->hide();
        fit();
        return;
    }
    m_status->setText(!m_notice.isEmpty() ? m_notice
                      : m_wifi.connected.isEmpty() ? "Not connected" : "Connected to " + m_wifi.connected);
    m_notice.clear();
    m_disc->setVisible(!m_wifi.connected.isEmpty());
    if (m_wifi.nets.isEmpty())
        { auto *none = makeLabel("No networks found", "MutedMenu", Qt::AlignHCenter); m_wifiList->addWidget(none); none->show(); }
    for (const Sys::WifiNet &n : std::as_const(m_wifi.nets)) {
        RowSpec s;
        s.text = n.ssid;
        s.icon = Icons::pixmap(Icons::Wifi, 20, Theme::Text, n.signal >= 66 ? 3 : n.signal >= 33 ? 2 : 1);
        s.iconPx = 20;
        s.height = 40;
        if (n.connected) { s.right = "Connected"; s.rightKind = "accent"; }
        else if (n.known) s.right = "Saved";
        else if (n.secured) s.rightIcon = Icons::pixmap(Icons::Lock, 14, Theme::Muted);
        auto *row = new Row(s);
        connect(row, &Row::clicked, this, [this, n]() {
            if (n.connected) return;
            if (n.known || !n.secured) {
                connectTo(n, QString());
            } else {
                m_pwNet = n;
                m_pwLabel->setText("Password for " + n.ssid);
                m_pwEdit->clear();
                m_pw->show();
                fit();
                m_pwEdit->setFocus();
            }
        });
        m_wifiList->addWidget(row);
        row->show();
    }
    fit();
}

void TrayFlyout::connectTo(const Sys::WifiNet &net, const QString &password)
{
    m_status->setText("Connecting to " + net.ssid + "...");
    const Sys::WifiNet n = net;
    runAsync(this, [n, password]() {
        QString err;
        const bool ok = Sys::wifiConnect(n.ssid, password, n.known, n.secured, &err);
        return std::make_pair(ok, err);
    }, [this](std::pair<bool, QString> r) {
        m_notice = r.first ? QString() : r.second;
        QTimer::singleShot(r.first ? 2500 : 0, this, [this]() { scan(); });
    });
}

void TrayFlyout::showPlans()
{
    clearLayout(m_planList);
    m_planLabel->setVisible(!m_plans.isEmpty());
    for (const Sys::PowerPlan &p : std::as_const(m_plans)) {
        RowSpec s;
        s.text = p.name;
        if (p.active) s.rightIcon = Icons::pixmap(Icons::Check, 16, Theme::Accent);
        auto *row = new Row(s);
        connect(row, &Row::clicked, this, [this, p]() {
            if (p.active) return;
            const QString guid = p.guid;
            runAsync(this, [guid]() { Sys::setPowerPlan(guid); return Sys::powerPlans(); },
                     [this](QList<Sys::PowerPlan> plans) { m_plans = plans; showPlans(); });
        });
        m_planList->addWidget(row);
        row->show();
    }
    fit();
}

AppsFlyout::AppsFlyout(QWidget *parent) : Flyout(parent)
{
    m_body->setContentsMargins(14, 12, 6, 12);

    auto *wrap = new QWidget;
    wrap->setFixedWidth(388);
    auto *lay = new QVBoxLayout(wrap);
    lay->setContentsMargins(0, 0, 0, 0);
    lay->setSpacing(0);

    auto *head = new QWidget;
    auto *h = new QHBoxLayout(head);
    h->setContentsMargins(0, 0, 8, 0);
    h->setSpacing(6);
    auto *titles = new QVBoxLayout;
    titles->setSpacing(0);
    titles->addWidget(makeLabel("Installed apps", "Head"));
    m_count = makeLabel("Loading...", "Muted");
    titles->addWidget(m_count);
    h->addLayout(titles);
    h->addStretch(1);
    auto *grid = smallButton("Grid view");
    h->addWidget(grid);
    lay->addWidget(head);
    lay->setContentsMargins(0, 0, 0, 0);
    addDivider(lay);

    m_search = new QLineEdit;
    m_search->setObjectName("Field");
    m_search->setPlaceholderText("Search apps");
    m_search->setFixedHeight(32);
    m_search->addAction(Icons::icon(Icons::Search, 16, Theme::Muted), QLineEdit::LeadingPosition);
    auto *searchRow = new QHBoxLayout;
    searchRow->setContentsMargins(0, 0, 8, 0);
    searchRow->addWidget(m_search);
    lay->addLayout(searchRow);
    lay->addSpacing(8);

    auto *listInner = new QWidget;
    listInner->setFixedWidth(380);
    m_list = new QVBoxLayout(listInner);
    m_list->setContentsMargins(0, 0, 0, 0);
    m_list->setSpacing(1);
    m_scroll = scrollWrap(listInner, 380);
    m_scroll->setFixedHeight(380);
    m_scroll->setFixedWidth(388);
    lay->addWidget(m_scroll);
    m_body->addWidget(wrap);

    m_debounce.setSingleShot(true);
    m_debounce.setInterval(120);
    connect(&m_debounce, &QTimer::timeout, this, &AppsFlyout::apply);
    connect(m_search, &QLineEdit::textChanged, this, [this]() { m_debounce.start(); });
    connect(m_search, &QLineEdit::returnPressed, this, [this]() {
        if (!m_filtered.isEmpty()) {
            emit launchRequested(m_filtered.first());
            emit closeRequested();
        }
    });
    connect(grid, &QPushButton::clicked, this, [this]() { emit openGrid(); emit closeRequested(); });
    connect(&Store::i(), &Store::appsChanged, this, &AppsFlyout::apply);
    connect(&Store::i(), &Store::iconsUpdated, this, [this]() {
        for (auto &pr : m_iconRows)
            if (pr.second) pr.second->setPixmap(Store::i().appIcon(pr.first, 28));
    });

    Store::i().reloadApps();
    apply();
    adjustSize();
}

void AppsFlyout::showEvent(QShowEvent *e)
{
    Flyout::showEvent(e);
    m_search->setFocus();
}

void AppsFlyout::apply()
{
    const Store &st = Store::i();
    if (!st.appsLoaded) {
        m_count->setText("Loading...");
        return;
    }
    const QString q = m_search->text().trimmed();
    m_filtered.clear();
    for (const Sys::AppEntry &a : st.apps)
        if (q.isEmpty() || a.name.contains(q, Qt::CaseInsensitive))
            m_filtered << a;
    m_count->setText(q.isEmpty() ? QString("%1 apps").arg(st.apps.size())
                                 : QString("%1 of %2 apps").arg(m_filtered.size()).arg(st.apps.size()));
    clearLayout(m_list);
    m_iconRows.clear();
    ++m_gen;
    if (m_filtered.isEmpty()) {
        auto *l = makeLabel("No apps found", "MutedMenu", Qt::AlignHCenter);
        l->setFixedHeight(60);
        m_list->addWidget(l);
        l->show();
    }
    m_list->addStretch(1);
    renderChunk(m_gen, 0);
}

void AppsFlyout::renderChunk(int gen, int start)
{
    if (gen != m_gen)
        return;
    constexpr int chunk = 30;
    for (int i = start; i < start + chunk && i < m_filtered.size(); ++i) {
        const Sys::AppEntry app = m_filtered[i];
        RowSpec s;
        s.text = app.name;
        s.sub = app.store ? "Store app" : "Desktop app";
        s.icon = Store::i().appIcon(app, 28);
        s.iconPx = 28;
        s.height = 54;
        auto *row = new Row(s);
        m_iconRows.append({app, row->iconLabel()});
        connect(row, &Row::clicked, this, [this, app]() { emit launchRequested(app); emit closeRequested(); });
        connect(row, &Row::rightClicked, this, [this, app]() { emit pinRequested(app); emit closeRequested(); });
        m_list->insertWidget(m_list->count() - 1, row);
        row->show();
    }
    if (start + chunk < m_filtered.size())
        QTimer::singleShot(10, this, [this, gen, start]() { renderChunk(gen, start + chunk); });
}

static QString agoText(double tsSeconds)
{
    const qint64 ts = qint64(tsSeconds);
    const qint64 d = qMax<qint64>(0, QDateTime::currentSecsSinceEpoch() - ts);
    if (d < 60) return "now";
    if (d < 3600) return QString("%1 min ago").arg(d / 60);
    if (d < 86400) return QString("%1 h ago").arg(d / 3600);
    return QDateTime::fromSecsSinceEpoch(ts).toString("MMM d");
}

static QFrame *notifCard(const Notif &n, int width)
{
    auto *card = new QFrame;
    card->setObjectName("NotifCard");
    auto *v = new QVBoxLayout(card);
    v->setContentsMargins(12, 8, 6, 11);
    v->setSpacing(2);

    auto *top = new QHBoxLayout;
    top->setContentsMargins(0, 0, 0, 0);
    top->setSpacing(6);
    top->addWidget(makeLabel(n.app.isEmpty() ? "Notification" : n.app, "Muted"), 1);
    top->addWidget(makeLabel(agoText(n.ts), "Muted", Qt::AlignRight));
    auto *x = new QToolButton;
    x->setObjectName("CardClose");
    x->setIcon(Icons::icon(Icons::Close, 12, Theme::Muted));
    x->setIconSize(QSize(12, 12));
    x->setFixedSize(22, 22);
    x->setCursor(Qt::PointingHandCursor);
    QObject::connect(x, &QToolButton::clicked, card, [id = n.id]() { Store::i().dismiss(id); });
    top->addWidget(x);
    v->addLayout(top);

    const int textW = width - 12 - 6 - 6;
    const std::pair<QString, const char *> parts[] = {{n.title, "CardTitle"}, {n.body, "CardBody"}};
    for (const auto &[text, obj] : parts) {
        if (text.isEmpty()) continue;
        auto *l = makeLabel(text, obj);
        l->setWordWrap(true);
        l->setAlignment(Qt::AlignLeft | Qt::AlignTop);
        l->setFixedWidth(textW);
        l->ensurePolished();
        l->setFixedHeight(l->heightForWidth(textW));
        v->addWidget(l);
    }
    return card;
}

NotificationFlyout::NotificationFlyout(QWidget *parent) : Flyout(parent)
{
    m_body->setContentsMargins(14, 12, 6, 12);
    constexpr int W = 340;

    auto *inner = new QWidget;
    inner->setFixedWidth(W);
    auto *lay = new QVBoxLayout(inner);
    lay->setContentsMargins(0, 0, 0, 0);
    lay->setSpacing(0);

    auto *head = new QWidget;
    auto *h = new QHBoxLayout(head);
    h->setContentsMargins(0, 0, 0, 0);
    h->addWidget(makeLabel("Notifications", "Head"));
    h->addStretch(1);
    m_clear = smallButton("Clear all");
    h->addWidget(m_clear);
    lay->addWidget(head);
    lay->addSpacing(8);

    auto *host = new QWidget;
    m_list = new QVBoxLayout(host);
    m_list->setContentsMargins(0, 0, 0, 0);
    m_list->setSpacing(6);
    lay->addWidget(host);

    m_scroll = scrollWrap(inner, maxScrollHeight(460));
    m_body->addWidget(m_scroll);
    connect(m_clear, &QPushButton::clicked, this, []() { Store::i().clearNotifications(); });
    connect(&Store::i(), &Store::notificationsChanged, this, &NotificationFlyout::render);
    render();
}

void NotificationFlyout::showEvent(QShowEvent *e)
{
    Flyout::showEvent(e);
    QTimer::singleShot(0, []() { Store::i().markSeen(); });
}

void NotificationFlyout::render()
{
    clearLayout(m_list);
    const auto &items = Store::i().notifications();
    m_clear->setVisible(!items.isEmpty());
    if (items.isEmpty()) {
        auto *empty = makeLabel("No new notifications", "MutedMenu", Qt::AlignCenter);
        empty->setFixedHeight(64);
        m_list->addWidget(empty);
        empty->show();
    }
    for (const Notif &n : items) {
        QFrame *card = notifCard(n, 340);
        m_list->addWidget(card);
        card->show();
    }
    QWidget *inner = m_scroll->widget();
    inner->layout()->activate();
    m_scroll->setFixedHeight(qMin(inner->sizeHint().height() + 2, maxScrollHeight(460)));
    adjustSize();
    emit sizeChanged();
}

ContextFlyout::ContextFlyout(const QString &appName, bool pinned, int windows, bool hasLocation, QWidget *parent)
    : Flyout(parent)
{
    auto *title = makeLabel(appName.size() > 28 ? appName.left(27) + QString::fromUtf8("\u2026") : appName, "Head");
    title->setContentsMargins(6, 0, 6, 6);
    m_body->addWidget(title);

    auto *sep = new QFrame;
    sep->setObjectName("Divider");
    sep->setFixedHeight(1);
    m_body->addWidget(sep);
    m_body->addSpacing(4);

    auto add = [this](const QString &text, bool enabled, auto signal) {
        RowSpec s;
        s.text = text;
        s.enabled = enabled;
        auto *r = new Row(s);
        r->setMinimumWidth(210);
        connect(r, &Row::clicked, this, [this, signal]() { emit (this->*signal)(); emit closeRequested(); });
        m_body->addWidget(r);
    };
    add(pinned ? "Unpin from bar" : "Pin to bar", true, &ContextFlyout::pinToggled);
    add(windows > 1 ? QString("Close all windows (%1)").arg(windows) : QString("Close window"),
        windows > 0, &ContextFlyout::closeAll);
    add("Open file location", hasLocation, &ContextFlyout::openLocation);
    adjustSize();
}

SettingsFlyout::SettingsFlyout(QWidget *parent) : Flyout(parent)
{
    RowSpec open; open.text = "Open settings"; open.height = 38;
    auto *openRow = new Row(open);
    connect(openRow, &Row::clicked, this, [this]() { emit openSettings(); emit closeRequested(); });
    m_body->addWidget(openRow);

    RowSpec q; q.text = "Quit Dock2Win"; q.height = 38;
    auto *quitRow = new Row(q);
    connect(quitRow, &Row::clicked, this, [this]() { emit quitRequested(); emit closeRequested(); });
    m_body->addWidget(quitRow);
    adjustSize();
}

ExtrasFlyout::ExtrasFlyout(QWidget *parent) : Flyout(parent)
{
    m_body->addWidget(makeLabel("Extra features", "Head"));
    auto *note = makeLabel("There are no extra features right now.", "Muted");
    note->setWordWrap(true);
    note->setFixedWidth(260);
    note->ensurePolished();
    note->setFixedHeight(note->heightForWidth(260) + 4);
    m_body->addWidget(note);
    adjustSize();
}

OverflowFlyout::OverflowFlyout(const QList<BarEntry> &entries, QWidget *parent) : Flyout(parent)
{
    auto *inner = new QWidget;
    auto *lay = new QVBoxLayout(inner);
    lay->setContentsMargins(0, 0, 0, 0);
    lay->setSpacing(1);
    if (entries.isEmpty()) {
        auto *l = makeLabel("No more apps", "MutedMenu", Qt::AlignHCenter);
        l->setFixedHeight(40);
        l->setMinimumWidth(190);
        lay->addWidget(l);
    }
    for (int i = 0; i < entries.size(); ++i) {
        RowSpec s;
        s.text = entries[i].name;
        s.icon = entries[i].icon;
        s.iconPx = 28;
        s.height = 54;
        auto *r = new Row(s);
        connect(r, &Row::clicked, this, [this, i]() { emit entryClicked(i); emit closeRequested(); });
        lay->addWidget(r);
    }
    auto *scroll = scrollWrap(inner, 54 * 7);
    m_body->setContentsMargins(14, 12, 6, 12);
    m_body->addWidget(scroll);
    adjustSize();
}
