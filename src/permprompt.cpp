#include "permprompt.h"
#include "metrics.h"
#include "store.h"
#include "theme.h"
#include "winapi.h"

#include <QCheckBox>
#include <QCloseEvent>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFontMetrics>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QMutex>
#include <QParallelAnimationGroup>
#include <QPainter>
#include <QPropertyAnimation>
#include <QPushButton>
#include <QScreen>
#include <QTimer>
#include <QVBoxLayout>
#include <QtConcurrent>
#include <atomic>

namespace Perm {

const QStringList Capabilities = {"microphone", "webcam", "location", "contacts", "appointments", "documentsLibrary",
                                  "picturesLibrary", "videosLibrary", "musicLibrary", "bluetoothSync", "radios",
                                  "userAccountInformation", "phoneCall"};

CapStyle styleFor(const QString &c)
{
    static const QMap<QString, CapStyle> t = {
        {"microphone", {QString::fromUtf8("\xF0\x9F\x8E\x99\xEF\xB8\x8F"), "microphone", "#ef4444"}},
        {"webcam", {QString::fromUtf8("\xF0\x9F\x93\xB7"), "camera", "#f97316"}},
        {"location", {QString::fromUtf8("\xF0\x9F\x93\x8D"), "location", "#22c55e"}},
        {"contacts", {QString::fromUtf8("\xF0\x9F\x91\xA5"), "contacts", "#3b82f6"}},
        {"appointments", {QString::fromUtf8("\xF0\x9F\x93\x85"), "calendar", "#8b5cf6"}},
        {"documentsLibrary", {QString::fromUtf8("\xF0\x9F\x93\x84"), "documents", "#06b6d4"}},
        {"picturesLibrary", {QString::fromUtf8("\xF0\x9F\x96\xBC\xEF\xB8\x8F"), "pictures", "#ec4899"}},
        {"videosLibrary", {QString::fromUtf8("\xF0\x9F\x8E\x9E\xEF\xB8\x8F"), "videos", "#d946ef"}},
        {"musicLibrary", {QString::fromUtf8("\xF0\x9F\x8E\xB5"), "music", "#eab308"}},
        {"bluetoothSync", {QString::fromUtf8("\xF0\x9F\x94\xB5"), "Bluetooth", "#3b82f6"}},
        {"radios", {QString::fromUtf8("\xF0\x9F\x93\xA1"), "radios", "#14b8a6"}},
        {"userAccountInformation", {QString::fromUtf8("\xF0\x9F\xAA\xAA"), "account info", "#6366f1"}},
        {"phoneCall", {QString::fromUtf8("\xF0\x9F\x93\x9E"), "phone calls", "#10b981"}},
    };
    return t.value(c, {QString::fromUtf8("\xF0\x9F\x94\x94"), c, Theme::Accent.name()});
}

QString appName(const QString &appIn)
{
    QString name = appIn;
    name.remove("[desktop] ");
    if (name.contains('#')) name = name.section('#', -1);
    else if (name.contains('_')) name = name.section('_', 0, 0);
    return name.isEmpty() ? QString("Unknown app") : name;
}

static QString choicesPath() { return Store::i().dataDir() + "/permission_choices.json"; }
static QMutex g_choiceLock;

QMap<QString, QString> loadChoices()
{
    QMap<QString, QString> out;
    QFile f(choicesPath());
    if (!f.open(QIODevice::ReadOnly)) return out;
    const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
    for (auto it = o.begin(); it != o.end(); ++it)
        if (it.key().contains('|') && (it.value() == "allow" || it.value() == "deny"))
            out.insert(it.key(), it.value().toString());
    return out;
}

void saveChoices(const QMap<QString, QString> &choices)
{
    QJsonObject o;
    for (auto it = choices.begin(); it != choices.end(); ++it) o.insert(it.key(), it.value());
    const QString tmp = choicesPath() + ".tmp";
    QFile f(tmp);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) return;
    f.write(QJsonDocument(o).toJson(QJsonDocument::Indented));
    f.close();
    QFile::remove(choicesPath());
    QFile::rename(tmp, choicesPath());
}

QString choice(const QString &capability, const QString &app)
{
    QMutexLocker lock(&g_choiceLock);
    return loadChoices().value(capability + "|" + app);
}

void setChoice(const QString &capability, const QString &app, const QString &decision)
{
    QMutexLocker lock(&g_choiceLock);
    QMap<QString, QString> c = loadChoices();
    c.insert(capability + "|" + app, decision);
    saveChoices(c);
}

static QString fakePath() { return QString::fromLocal8Bit(qgetenv("D2W_CONSENT_FILE")); }

QList<Entry> entries(const QString &capability)
{
    QList<Entry> out;
    if (!fakePath().isEmpty()) {
        QFile f(fakePath());
        if (!f.open(QIODevice::ReadOnly)) return out;
        for (const QJsonValue &v : QJsonDocument::fromJson(f.readAll()).array()) {
            const QJsonObject o = v.toObject();
            if (o.value("capability").toString() != capability) continue;
            Entry e;
            e.capability = capability;
            e.subkey = o.value("subkey").toString();
            e.app = o.value("app").toString();
            e.value = o.value("value").toString();
            e.lastStart = quint64(o.value("last").toDouble());
            out << e;
        }
        return out;
    }
    for (const winapi::ConsentEntry &c : winapi::consentEntries(capability.toStdWString())) {
        Entry e;
        e.capability = capability;
        e.subkey = QString::fromStdWString(c.subkey);
        e.app = QString::fromStdWString(c.app);
        e.value = QString::fromStdWString(c.value);
        e.lastStart = c.lastStart;
        out << e;
    }
    return out;
}

static bool setValue(const Entry &e, bool allow)
{
    if (!fakePath().isEmpty()) {
        QFile f(fakePath());
        if (!f.open(QIODevice::ReadWrite)) return false;
        QJsonArray arr = QJsonDocument::fromJson(f.readAll()).array();
        for (int i = 0; i < arr.size(); ++i) {
            QJsonObject o = arr[i].toObject();
            if (o.value("capability") == e.capability && o.value("subkey") == e.subkey) {
                o.insert("value", allow ? "Allow" : "Deny");
                arr[i] = o;
            }
        }
        f.resize(0);
        f.write(QJsonDocument(arr).toJson());
        return true;
    }
    return winapi::consentSetValue(e.capability.toStdWString(), e.subkey.toStdWString(), allow);
}

static QString currentValue(const Entry &e)
{
    for (const Entry &x : entries(e.capability))
        if (x.subkey == e.subkey) return x.value;
    return QString();
}

QString safeDeny(const Entry &e, bool kill)
{
    const QString name = appName(e.app);
    if (!setValue(e, false)) return QString("Couldn't write Deny for %1.").arg(name);
    const QString v = currentValue(e);
    if (v != "Deny") return QString("Deny didn't stick for %1 (value is '%2').").arg(name, v);
    if (kill && fakePath().isEmpty()) {
        static const std::vector<std::wstring> protectedNames = {
            L"explorer.exe", L"svchost.exe", L"csrss.exe", L"winlogon.exe", L"dwm.exe", L"services.exe", L"lsass.exe",
            L"system", L"taskhostw.exe", L"sihost.exe", L"runtimebroker.exe", L"audiodg.exe", L"searchhost.exe",
            L"shellexperiencehost.exe"};
        std::wstring exe, pkg;
        if (e.subkey.toLower().startsWith("nonpackaged\\")) {
            QString p = e.subkey.section('\\', 1);
            p.replace('#', '\\');
            exe = p.toLower().toStdWString();
        } else {
            pkg = e.subkey.section('_', 0, 0).toLower().toStdWString();
        }
        winapi::terminateMatching(exe, pkg, protectedNames);
    }
    return QString();
}

QString lastTimeText(quint64 ft)
{
    if (!ft) return "just now";
    const qint64 secs = qint64((ft - 116444736000000000ULL) / 10000000ULL);
    return QDateTime::fromSecsSinceEpoch(secs).toString("HH:mm:ss");
}

}

namespace {
std::atomic<bool> g_kill{false};

struct PermPoller : QObject
{
    Q_OBJECT
public:
    QMap<QString, quint64> lastSeen;
    bool first = true;
    QTimer *timer = nullptr;
public slots:
    void begin()
    {
        timer = new QTimer(this);
        timer->setInterval(1000);
        connect(timer, &QTimer::timeout, this, &PermPoller::tick);
        timer->start();
        tick();
    }
    void tick()
    {
        for (const QString &cap : Perm::Capabilities) {
            for (const Perm::Entry &e : Perm::entries(cap)) {
                const QString key = e.capability + "|" + e.subkey;
                if (first) { if (e.lastStart) lastSeen[key] = e.lastStart; continue; }
                if (e.lastStart && e.lastStart != lastSeen.value(key)) {
                    lastSeen[key] = e.lastStart;
                    const QString c = Perm::choice(e.capability, e.app);
                    if (c == "deny") {
                        const QString err = Perm::safeDeny(e, g_kill);
                        if (!err.isEmpty()) emit failed(err);
                    } else if (c.isEmpty()) {
                        emit ask(e.capability, e.subkey, e.app, e.value, e.lastStart);
                    }
                }
            }
        }
        first = false;
    }
signals:
    void ask(const QString &capability, const QString &subkey, const QString &app, const QString &value, quint64 last);
    void failed(const QString &text);
};
}

class PermissionPrompt::Card : public QWidget
{
public:
    Card(const Perm::Entry &entry, QObject *owner) : QWidget(nullptr, Qt::Tool | Qt::FramelessWindowHint |
                                                                          Qt::WindowStaysOnTopHint | Qt::NoDropShadowWindowHint),
        m_entry(entry)
    {
        Q_UNUSED(owner)
        setAttribute(Qt::WA_TranslucentBackground);
        ensurePolished();
        const Perm::CapStyle cs = Perm::styleFor(entry.capability);
        const int cr = qBound(0, Store::i().num("corner_radius", 14), 20);
        m_radius = S(qMax(4, cr));
        const int radRow = S(qMax(3, qRound(cr * 0.75))), radBtn = S(qMax(3, qRound(cr * 0.6)));
        const int pad = S(16), badge = S(44), gap = S(12), width = S(360);
        const int textW = width - 2 * pad - badge - gap;
        setFixedWidth(width);

        QFont head = font(), menu = font(), label = font();
        head.setPixelSize(S(13)); head.setBold(true);
        menu.setPixelSize(S(12));
        label.setPixelSize(S(11));

        auto *root = new QVBoxLayout(this);
        root->setContentsMargins(pad, pad, pad, pad);
        root->setSpacing(S(12));
        auto *headRow = new QHBoxLayout;
        headRow->setSpacing(gap);
        auto *mark = new QLabel(cs.emoji);
        mark->setAlignment(Qt::AlignCenter);
        mark->setFixedSize(badge, badge);
        const QColor acc(cs.accent);
        mark->setStyleSheet(QString("background: rgba(%1,%2,%3,38); border: 1px solid rgba(%1,%2,%3,85); border-radius: %4px; font-size: %5px;")
                                .arg(acc.red()).arg(acc.green()).arg(acc.blue()).arg(radRow).arg(S(20)));
        headRow->addWidget(mark, 0, Qt::AlignTop);

        auto *texts = new QVBoxLayout;
        texts->setSpacing(S(2));
        auto addLabel = [&](const QString &text, const QFont &f, const QColor &c, bool wrap) {
            auto *l = new QLabel;
            l->setFont(f);
            l->setStyleSheet(QString("color: %1; background: transparent; font-size: %2px; font-weight: %3;")
                                 .arg(c.name()).arg(f.pixelSize()).arg(f.bold() ? "bold" : "normal"));
            l->setAlignment(Qt::AlignLeft | Qt::AlignTop);
            l->setFixedWidth(textW);
            if (wrap) {
                l->setWordWrap(true);
                l->setText(text);
                const QRect r = QFontMetrics(f).boundingRect(0, 0, textW, 10000, Qt::TextWordWrap, text);
                l->setFixedHeight(r.height() + 2);
            } else {
                l->setText(QFontMetrics(f).elidedText(text, Qt::ElideRight, textW));
            }
            texts->addWidget(l);
        };
        addLabel(Perm::appName(entry.app), head, Theme::Text, true);
        addLabel(QString("is accessing your %1").arg(cs.label), menu, Theme::Muted, true);
        addLabel(Perm::lastTimeText(entry.lastStart), label, Theme::Muted, false);
        headRow->addLayout(texts, 1);
        root->addLayout(headRow);

        m_remember = new QCheckBox("Remember my choice for this app");
        m_remember->setFont(label);
        m_remember->setCursor(Qt::PointingHandCursor);
        m_remember->setStyleSheet(QString(
            "QCheckBox { color: %1; spacing: %2px; background: transparent; font-size: %8px; }"
            "QCheckBox::indicator { width: %3px; height: %3px; border-radius: %4px; border: 1px solid %5; background: %6; }"
            "QCheckBox::indicator:checked { background: %7; border-color: %7; }")
                                      .arg(Theme::Muted.name()).arg(S(8)).arg(S(16)).arg(S(5)).arg(Theme::Border.name())
                                      .arg(Theme::HoverBg.name()).arg(Theme::Accent.name()).arg(S(11)));
        root->addWidget(m_remember);

        auto *buttons = new QHBoxLayout;
        buttons->setSpacing(S(10));
        auto button = [&](const QString &text, const QColor &bg, const QColor &hover, const QColor &fg, const char *decision) {
            auto *b = new QPushButton(text);
            b->setFont(menu);
            b->setFixedHeight(S(34));
            b->setCursor(Qt::PointingHandCursor);
            b->setFocusPolicy(Qt::NoFocus);
            b->setStyleSheet(QString("QPushButton { background: %1; color: %2; border: none; border-radius: %3px; font-size: %5px; }"
                                     "QPushButton:hover { background: %4; }").arg(bg.name(), fg.name()).arg(radBtn).arg(hover.name()).arg(S(12)));
            QObject::connect(b, &QPushButton::clicked, this, [this, decision]() { respond(decision); });
            buttons->addWidget(b, 1);
        };
        button("Deny", Theme::Btn, Theme::BtnHover, Theme::Text, "deny");
        button("Allow", Theme::Accent, Theme::AccentHover, Theme::AccentText, "allow");
        root->addLayout(buttons);

        root->activate();
        setFixedHeight(sizeHint().height());
        const QPoint c = QGuiApplication::primaryScreen()->geometry().center();
        m_target = QPoint(c.x() - width / 2, c.y() - height() / 2);
    }

    std::function<void()> onClosed;
    std::function<void(const Perm::Entry &, const QString &, bool)> onDecision;

    void present()
    {
        m_backdrop = new QWidget(nullptr, Qt::Tool | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint |
                                              Qt::WindowDoesNotAcceptFocus | Qt::NoDropShadowWindowHint);
        m_backdrop->setAttribute(Qt::WA_TranslucentBackground);
        m_backdrop->setAttribute(Qt::WA_ShowWithoutActivating);
        m_backdrop->setGeometry(QGuiApplication::primaryScreen()->virtualGeometry());
        m_backdrop->setAutoFillBackground(false);
        m_backdrop->installEventFilter(this);
        m_backdrop->setWindowOpacity(0.0);
        m_backdrop->show();
        fade(m_backdrop, 0.0, 1.0, 220);

        const QPoint offset(0, S(18));
        setWindowOpacity(0.0);
        move(m_target + offset);
        show();
        raise();
        takeFocus();
        auto *group = new QParallelAnimationGroup(this);
        auto *pos = new QPropertyAnimation(this, "pos");
        pos->setDuration(300);
        pos->setStartValue(m_target + offset);
        pos->setEndValue(m_target);
        pos->setEasingCurve(QEasingCurve::OutCubic);
        auto *op = new QPropertyAnimation(this, "windowOpacity");
        op->setDuration(220);
        op->setStartValue(0.0);
        op->setEndValue(1.0);
        group->addAnimation(pos);
        group->addAnimation(op);
        group->start(QAbstractAnimation::DeleteWhenStopped);
        m_guard = new QTimer(this);
        connect(m_guard, &QTimer::timeout, this, [this]() {
            if (m_done) return;
            if (m_backdrop) m_backdrop->raise();
            raise();
            if (!isActiveWindow()) takeFocus();
        });
        m_guard->start(400);
    }

    void abort()
    {
        m_done = true;
        onClosed = nullptr;
        release();
        deleteLater();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(QPen(Theme::Border, 1));
        p.setBrush(Theme::PopupBg);
        p.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), m_radius, m_radius);
    }
    void closeEvent(QCloseEvent *e) override
    {
        if (m_done) QWidget::closeEvent(e);
        else e->ignore();
    }
    bool eventFilter(QObject *obj, QEvent *e) override
    {
        if (obj == m_backdrop) {
            if (e->type() == QEvent::Paint) {
                QPainter(m_backdrop).fillRect(m_backdrop->rect(), QColor(0, 0, 0, 150));
                return true;
            }
            switch (e->type()) {
            case QEvent::MouseButtonPress: case QEvent::MouseButtonRelease: case QEvent::MouseButtonDblClick: case QEvent::Wheel:
                return true;
            default: break;
            }
        }
        return QWidget::eventFilter(obj, e);
    }

private:
    static void fade(QWidget *w, double from, double to, int ms, std::function<void()> done = {})
    {
        auto *a = new QPropertyAnimation(w, "windowOpacity", w);
        a->setDuration(ms);
        a->setStartValue(from);
        a->setEndValue(to);
        if (done) QObject::connect(a, &QPropertyAnimation::finished, w, done);
        a->start(QAbstractAnimation::DeleteWhenStopped);
    }
    void takeFocus()
    {
        winapi::activateWindow(static_cast<unsigned long long>(winId()));
        activateWindow();
    }
    void release()
    {
        if (m_guard) m_guard->stop();
        if (m_backdrop) { m_backdrop->hide(); m_backdrop->deleteLater(); m_backdrop = nullptr; }
        hide();
    }
    void respond(const QString &decision)
    {
        if (m_done) return;
        m_done = true;
        if (onDecision) onDecision(m_entry, decision, m_remember->isChecked());
        if (m_guard) m_guard->stop();
        if (m_backdrop) fade(m_backdrop, m_backdrop->windowOpacity(), 0.0, 220);
        fade(this, windowOpacity(), 0.0, 220, [this]() {
            release();
            if (onClosed) onClosed();
            deleteLater();
        });
    }

    Perm::Entry m_entry;
    QCheckBox *m_remember = nullptr;
    QWidget *m_backdrop = nullptr;
    QTimer *m_guard = nullptr;
    QPoint m_target;
    int m_radius = 12;
    bool m_done = false;
};

PermissionPrompt::PermissionPrompt(QObject *parent) : QObject(parent) {}

PermissionPrompt::~PermissionPrompt()
{
    stop();
}

void PermissionPrompt::notifyError(const QString &text)
{
    Store::i().post("Permission Prompt", "Couldn't complete that", text);
}

void PermissionPrompt::configure()
{
    const Store &s = Store::i();
    m_kill = s.flag("perm_kill_on_deny", false);
    g_kill = m_kill;
    const qint64 test = qint64(s.settings().value("perm_test").toDouble());
    if (m_testSeen < 0) m_testSeen = test;
    else if (test != m_testSeen) { m_testSeen = test; showTest(); }
    const bool want = s.flag("perm_prompt", false);
    if (want && !m_enabled) start();
    else if (!want && m_enabled) stop();
}

void PermissionPrompt::start()
{
    m_enabled = true;
    m_thread = new QThread(this);
    auto *poller = new PermPoller;
    poller->moveToThread(m_thread);
    connect(m_thread, &QThread::started, poller, &PermPoller::begin);
    connect(m_thread, &QThread::finished, poller, &QObject::deleteLater);
    connect(poller, &PermPoller::ask, this, [this](const QString &c, const QString &sub, const QString &app,
                                                    const QString &value, quint64 last) {
        Perm::Entry e;
        e.capability = c; e.subkey = sub; e.app = app; e.value = value; e.lastStart = last;
        push(e);
    });
    connect(poller, &PermPoller::failed, this, [](const QString &t) { notifyError(t); });
    m_thread->start();
}

void PermissionPrompt::stop()
{
    m_enabled = false;
    if (m_thread) {
        m_thread->quit();
        m_thread->wait(3000);
        delete m_thread;
        m_thread = nullptr;
    }
    m_waiting.clear();
    m_pendingKeys.clear();
    if (m_current) { m_current->abort(); m_current = nullptr; }
}

void PermissionPrompt::showTest()
{
    Perm::Entry e;
    e.capability = "microphone";
    e.app = "[desktop] Dock2Win test";
    e.subkey = "NonPackaged\\test";
    e.value = "Allow";
    e.test = true;
    push(e);
}

void PermissionPrompt::push(const Perm::Entry &entry)
{
    const QString key = entry.capability + "|" + entry.subkey;
    if (m_pendingKeys.contains(key)) return;
    m_pendingKeys << key;
    m_waiting.append(entry);
    if (!m_current) next();
}

void PermissionPrompt::next()
{
    if (m_waiting.isEmpty()) { m_current = nullptr; return; }
    const Perm::Entry entry = m_waiting.takeFirst();
    const QString key = entry.capability + "|" + entry.subkey;
    auto *card = new Card(entry, this);
    m_current = card;
    card->onDecision = [this](const Perm::Entry &e, const QString &decision, bool remember) {
        if (e.test) return;
        if (decision == "deny") {
            const bool kill = m_kill;
            (void)QtConcurrent::run([e, kill]() {
                const QString err = Perm::safeDeny(e, kill);
                if (!err.isEmpty()) QMetaObject::invokeMethod(qApp, [err]() { notifyError(err); }, Qt::QueuedConnection);
            });
        }
        if (remember) Perm::setChoice(e.capability, e.app, decision);
    };
    card->onClosed = [this, key]() {
        m_pendingKeys.removeAll(key);
        next();
    };
    card->present();
}

#include "permprompt.moc"
