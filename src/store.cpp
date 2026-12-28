#include "store.h"
#include "icons.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileIconProvider>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QJsonDocument>
#include <QImage>
#include "winapi.h"
#include <QLocalServer>
#include <QLocalSocket>
#include <QUuid>
#include <QtConcurrent>

static const char *kPipe = "Dock2Win-notify";
QString Store::s_dirOverride;

void Store::setDataDir(const QString &dir) { s_dirOverride = dir; }

Store &Store::i()
{
    static Store s;
    return s;
}

QString Store::normPath(const QString &path)
{
    return QDir::fromNativeSeparators(path).toLower();
}

Store::Store()
{
    if (!s_dirOverride.isEmpty())
        m_dir = s_dirOverride;
    else if (!qEnvironmentVariable("APPDATA").isEmpty())
        m_dir = qEnvironmentVariable("APPDATA") + "/Dock2Win";
    else
        m_dir = QDir::homePath() + "/.config/Dock2Win";
    QDir().mkpath(m_dir);
    loadAll();
    m_pool.setMaxThreadCount(2);
    m_iconTimer.setSingleShot(true);
    m_iconTimer.setInterval(120);
    connect(&m_iconTimer, &QTimer::timeout, this, &Store::iconsUpdated);
}

QJsonObject Store::readObject(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(f.readAll()).object() : QJsonObject();
}

QJsonArray Store::readArray(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(f.readAll()).array() : QJsonArray();
}

void Store::writeJson(const QString &path, const QJsonDocument &doc)
{
    const QString tmp = path + ".tmp";
    QFile f(tmp);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return;
    f.write(doc.toJson(QJsonDocument::Indented));
    f.close();
    QFile::remove(path);
    QFile::rename(tmp, path);
}

static qint64 mtime(const QString &path)
{
    return QFileInfo(path).lastModified().toMSecsSinceEpoch();
}

void Store::loadAll()
{
    m_settings = readObject(m_dir + "/settings.json");
    m_settingsMtime = mtime(m_dir + "/settings.json");
    m_apps = readArray(m_dir + "/apps.json");
    m_appsMtime = mtime(m_dir + "/apps.json");

    for (const QJsonValue &v : readArray(m_dir + "/starred_apps.json"))
        if (v.isString() && !v.toString().isEmpty())
            m_starred.insert(v.toString());

    const QJsonObject n = readObject(m_dir + "/notif_history.json");
    m_seen = n.value("seen").toDouble();
    for (const QJsonValue &v : n.value("items").toArray()) {
        const QJsonObject o = v.toObject();
        if (!o.value("ts").isDouble()) continue;
        Notif it{o.value("id").toString(QUuid::createUuid().toString(QUuid::Id128).left(12)),
                 o.value("app").toString(), o.value("title").toString(), o.value("body").toString(),
                 o.value("ts").toDouble()};
        if (!it.title.isEmpty() || !it.body.isEmpty())
            m_notifs << it;
    }
}

void Store::pollFiles()
{
    const qint64 sm = mtime(m_dir + "/settings.json");
    if (sm != m_settingsMtime) {
        m_settingsMtime = sm;
        m_settings = readObject(m_dir + "/settings.json");
        emit settingsChanged();
    }
    const qint64 am = mtime(m_dir + "/apps.json");
    if (am != m_appsMtime) {
        m_appsMtime = am;
        m_apps = readArray(m_dir + "/apps.json");
        emit pinnedChanged();
    }
}

bool Store::flag(const QString &key, bool def) const
{
    const QJsonValue v = m_settings.value(key);
    return v.isBool() ? v.toBool() : def;
}

int Store::num(const QString &key, int def) const
{
    const QJsonValue v = m_settings.value(key);
    return v.isDouble() ? int(qRound(v.toDouble())) : def;
}

QString Store::str(const QString &key, const QString &def) const
{
    const QJsonValue v = m_settings.value(key);
    return v.isString() ? v.toString() : def;
}

void Store::setSetting(const QString &key, const QJsonValue &value)
{
    m_settings.insert(key, value);
    saveSettings();
    emit settingsChanged();
}

void Store::saveSettings()
{
    writeJson(m_dir + "/settings.json", QJsonDocument(m_settings));
    m_settingsMtime = mtime(m_dir + "/settings.json");
}

static Pinned toPinned(const QJsonObject &o)
{
    Pinned p;
    p.id = o.value("id").toString();
    p.name = o.value("name").toString();
    p.path = o.value("path").toString();
    p.icon = o.value("custom_icon").toString();
    if (p.icon.isEmpty() || !QFileInfo::exists(p.icon))
        p.icon = o.value("icon").toString();
    p.args = o.value("args").toString();
    p.cwd = o.value("cwd").toString();
    QString target = p.path;
    if (target.endsWith(".lnk", Qt::CaseInsensitive)) {
        const QString t = QFileInfo(target).symLinkTarget();
        if (!t.isEmpty()) target = t;
    }
    p.exe = Store::normPath(target);
    return p;
}

QList<Pinned> Store::pinned() const
{
    QList<Pinned> out;
    for (const QJsonValue &v : m_apps) {
        const QJsonObject o = v.toObject();
        if (o.value("type").toString() == "folder") {
            for (const QJsonValue &m : o.value("apps").toArray())
                if (!m.toObject().value("path").toString().isEmpty())
                    out << toPinned(m.toObject());
        } else if (!o.value("path").toString().isEmpty() && !o.value("name").toString().isEmpty()) {
            out << toPinned(o);
        }
    }
    return out;
}

bool Store::isPinned(const QString &exe, const QString &name) const
{
    for (const Pinned &p : pinned())
        if ((!exe.isEmpty() && p.exe == exe) || (exe.isEmpty() && p.name == name))
            return true;
    return false;
}

void Store::pin(const QString &name, const QString &path)
{
    if (path.isEmpty())
        return;
    QString target = path;
    if (target.endsWith(".lnk", Qt::CaseInsensitive) && !QFileInfo(target).symLinkTarget().isEmpty())
        target = QFileInfo(target).symLinkTarget();
    if (isPinned(normPath(target), name))
        return;
    QJsonObject o;
    o.insert("id", QString::fromLatin1(QCryptographicHash::hash(path.toUtf8(), QCryptographicHash::Md5).toHex()));
    o.insert("name", name);
    o.insert("path", path);
    m_apps.append(o);
    saveApps();
    emit pinnedChanged();
}

void Store::unpin(const QString &id)
{
    for (int i = 0; i < m_apps.size(); ++i) {
        QJsonObject o = m_apps[i].toObject();
        if (o.value("id").toString() == id) { m_apps.removeAt(i); saveApps(); emit pinnedChanged(); return; }
        if (o.value("type").toString() == "folder") {
            QJsonArray members = o.value("apps").toArray();
            for (int j = 0; j < members.size(); ++j) {
                if (members[j].toObject().value("id").toString() == id) {
                    members.removeAt(j);
                    if (members.isEmpty()) m_apps.removeAt(i);
                    else { o.insert("apps", members); m_apps[i] = o; }
                    saveApps();
                    emit pinnedChanged();
                    return;
                }
            }
        }
    }
}

void Store::setRawApps(const QJsonArray &apps)
{
    m_apps = apps;
    saveApps();
    emit pinnedChanged();
}

void Store::saveApps()
{
    writeJson(m_dir + "/apps.json", QJsonDocument(m_apps));
    m_appsMtime = mtime(m_dir + "/apps.json");
}

void Store::toggleStar(const QString &name)
{
    const QString key = name.trimmed().toCaseFolded();
    if (!m_starred.remove(key))
        m_starred.insert(key);
    saveStarred();
}

void Store::saveStarred()
{
    QStringList keys(m_starred.begin(), m_starred.end());
    keys.sort();
    QJsonArray arr;
    for (const QString &k : keys) arr.append(k);
    writeJson(m_dir + "/starred_apps.json", QJsonDocument(arr));
}

static QString shorten(const QString &text, int limit)
{
    const QString t = text.simplified();
    return t.size() <= limit ? t : t.left(limit - 1).trimmed() + QString::fromUtf8("\u2026");
}

void Store::post(const QString &appName, const QString &titleIn, const QString &bodyIn)
{
    const QString app = shorten(appName, 60), title = shorten(titleIn, 120), body = shorten(bodyIn, 400);
    if (title.isEmpty() && body.isEmpty())
        return;
    const double now = QDateTime::currentMSecsSinceEpoch() / 1000.0;
    if (!m_notifs.isEmpty()) {
        const Notif &l = m_notifs.first();
        if (l.app == app && l.title == title && l.body == body && now - l.ts < 2)
            return;
    }
    m_notifs.prepend(Notif{QUuid::createUuid().toString(QUuid::Id128).left(12), app, title, body, now});
    while (m_notifs.size() > 50) m_notifs.removeLast();
    saveNotifs();
    emit notificationsChanged();
}

void Store::dismiss(const QString &id)
{
    for (int i = 0; i < m_notifs.size(); ++i)
        if (m_notifs[i].id == id) { m_notifs.removeAt(i); break; }
    saveNotifs();
    emit notificationsChanged();
}

void Store::clearNotifications()
{
    m_notifs.clear();
    saveNotifs();
    emit notificationsChanged();
}

void Store::markSeen()
{
    if (!m_notifs.isEmpty() && m_notifs.first().ts > m_seen) {
        m_seen = QDateTime::currentMSecsSinceEpoch() / 1000.0;
        saveNotifs();
        emit notificationsChanged();
    }
}

int Store::unread() const
{
    int c = 0;
    for (const Notif &n : m_notifs) c += n.ts > m_seen ? 1 : 0;
    return c;
}

void Store::saveNotifs()
{
    if (!flag("notif_save_history", true))
        return;
    QJsonArray items;
    for (const Notif &n : m_notifs)
        items.append(QJsonObject{{"id", n.id}, {"app", n.app}, {"title", n.title}, {"body", n.body}, {"ts", n.ts}});
    writeJson(m_dir + "/notif_history.json", QJsonDocument(QJsonObject{{"seen", m_seen}, {"items", items}}));
}

void Store::reloadApps(bool force)
{
    const qint64 now = QDateTime::currentSecsSinceEpoch();
    if (m_loading || (!force && appsLoaded && now - m_appsTime < 300))
        return;
    m_loading = true;
    auto *w = new QFutureWatcher<QList<Sys::AppEntry>>(this);
    connect(w, &QFutureWatcher<QList<Sys::AppEntry>>::finished, this, [this, w]() {
        const auto list = w->result();
        w->deleteLater();
        m_loading = false;
        if (!list.isEmpty() || !appsLoaded) {
            apps = list;
            appsLoaded = true;
            m_appsTime = QDateTime::currentSecsSinceEpoch();
            for (const Sys::AppEntry &a : std::as_const(apps))
                requestIcon(iconSourceFor(a));
        }
        emit appsChanged();
    });
    w->setFuture(QtConcurrent::run([]() { return Sys::installedApps(); }));
}

QString Store::iconSourceFor(const Sys::AppEntry &app)
{
    if (app.launch.startsWith("shell:AppsFolder", Qt::CaseInsensitive))
        return app.launch;
    return app.iconPath.isEmpty() ? app.launch : app.iconPath;
}

QImage Store::loadIconImage(const QString &source) const
{
    const QString dir = m_dir + "/app_icon_cache";
    QDir().mkpath(dir);
    const QString file = dir + "/" +
        QString::fromLatin1(QCryptographicHash::hash(source.toLower().toUtf8(), QCryptographicHash::Sha1).toHex()) + ".png";
    const QFileInfo fi(file);
    if (fi.exists() && fi.lastModified().secsTo(QDateTime::currentDateTime()) < 30 * 86400) {
        QImage cached(file);
        if (!cached.isNull()) return cached.convertToFormat(QImage::Format_ARGB32);
    }
#ifdef Q_OS_WIN
    const QString native = source.startsWith("shell:", Qt::CaseInsensitive) ? source : QDir::toNativeSeparators(source);
    const winapi::Bitmap b = winapi::shellIcon(native.toStdWString(), 128);
    if (b.w > 0 && b.h > 0) {
        QImage img(b.bgra.data(), b.w, b.h, b.w * 4, QImage::Format_ARGB32);
        QImage copy = img.copy();
        copy.save(file);
        return copy;
    }
#endif
    return QImage();
}

void Store::requestIcon(const QString &source)
{
    if (source.isEmpty() || m_pending.contains(source) || m_shell.contains(source))
        return;
    m_pending.insert(source);
    auto *w = new QFutureWatcher<QImage>(this);
    connect(w, &QFutureWatcher<QImage>::finished, this, [this, w, source]() {
        const QImage img = w->result();
        w->deleteLater();
        m_pending.remove(source);
        m_shell.insert(source, img.isNull() ? QPixmap() : QPixmap::fromImage(img));
        if (!img.isNull() && !m_iconTimer.isActive())
            m_iconTimer.start();
    });
    w->setFuture(QtConcurrent::run(&m_pool, [this, source]() { return loadIconImage(source); }));
}

QPixmap Store::fileIcon(const QString &path, const QString &fallbackName, int px)
{
    if (path.isEmpty())
        return Icons::letterIcon(fallbackName, px);
    const QString key = path + "|" + QString::number(px);
    auto it = m_icons.constFind(key);
    if (it != m_icons.constEnd())
        return *it;

    auto finish = [&](QPixmap big) {
        QPixmap pm = big.scaled(px * 2, px * 2, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        pm.setDevicePixelRatio(2);
        m_icons.insert(key, pm);
        return pm;
    };

    if (path.endsWith(".png", Qt::CaseInsensitive) || path.endsWith(".ico", Qt::CaseInsensitive)) {
        QPixmap pm(path);
        if (!pm.isNull()) return finish(pm);
    }
#ifdef Q_OS_WIN
    const auto sh = m_shell.constFind(path);
    if (sh != m_shell.constEnd()) {
        if (!sh->isNull()) return finish(*sh);
        return Icons::letterIcon(fallbackName, px);
    }
    requestIcon(path);
    return Icons::letterIcon(fallbackName, px);
#else
    if (QFileInfo::exists(path)) {
        const QIcon ic = QFileIconProvider().icon(QFileInfo(path));
        if (!ic.isNull() && !ic.availableSizes().isEmpty()) {
            const QPixmap big = ic.pixmap(QSize(px * 2, px * 2));
            if (!big.isNull()) return finish(big);
        }
    }
    return Icons::letterIcon(fallbackName, px);
#endif
}

QPixmap Store::appIcon(const Sys::AppEntry &app, int px)
{
    return fileIcon(iconSourceFor(app), app.name, px);
}

void Store::startNotifyServer()
{
    auto *srv = new QLocalServer(this);
    QLocalServer::removeServer(kPipe);
    srv->listen(kPipe);
    connect(srv, &QLocalServer::newConnection, this, [this, srv]() {
        while (QLocalSocket *c = srv->nextPendingConnection()) {
            connect(c, &QLocalSocket::readyRead, this, [this, c]() {
                const QJsonObject o = QJsonDocument::fromJson(c->readAll()).object();
                if (!o.isEmpty())
                    post(o.value("app").toString("Notification"), o.value("title").toString(),
                         o.value("body").toString());
                c->disconnectFromServer();
            });
            connect(c, &QLocalSocket::disconnected, c, &QObject::deleteLater);
        }
    });
}

bool Store::sendNotify(const QString &app, const QString &title, const QString &body)
{
    QLocalSocket s;
    s.connectToServer(kPipe);
    if (!s.waitForConnected(1500))
        return false;
    s.write(QJsonDocument(QJsonObject{{"app", app}, {"title", title}, {"body", body}}).toJson(QJsonDocument::Compact));
    s.flush();
    s.waitForBytesWritten(1500);
    return true;
}
