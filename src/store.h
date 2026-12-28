#pragma once
#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QObject>
#include <QPixmap>
#include <QSet>
#include <QThreadPool>
#include <QTimer>
#include "system.h"

struct Pinned
{
    QString id, name, path, icon, args, cwd;
    QString exe;
};

struct Notif
{
    QString id, app, title, body;
    double ts = 0;
};

class Store : public QObject
{
    Q_OBJECT
public:
    static Store &i();
    static void setDataDir(const QString &dir);
    static QString normPath(const QString &path);
    QString dataDir() const { return m_dir; }

    const QJsonObject &settings() const { return m_settings; }
    bool    flag(const QString &key, bool def) const;
    int     num(const QString &key, int def) const;
    QString str(const QString &key, const QString &def) const;
    void    setSetting(const QString &key, const QJsonValue &value);
    void    pollFiles();

    QList<Pinned> pinned() const;
    bool isPinned(const QString &exe, const QString &name) const;
    void pin(const QString &name, const QString &path);
    void unpin(const QString &id);

    QJsonArray rawApps() const { return m_apps; }
    void       setRawApps(const QJsonArray &apps);

    bool isStarred(const QString &name) const { return m_starred.contains(name.trimmed().toCaseFolded()); }
    void toggleStar(const QString &name);

    const QList<Notif> &notifications() const { return m_notifs; }
    void post(const QString &app, const QString &title, const QString &body);
    void dismiss(const QString &id);
    void clearNotifications();
    void markSeen();
    int unread() const;

    QList<Sys::AppEntry> apps;
    bool appsLoaded = false;
    void reloadApps(bool force = false);
    QPixmap appIcon(const Sys::AppEntry &app, int px);
    QPixmap fileIcon(const QString &path, const QString &fallbackName, int px);
    static QString iconSourceFor(const Sys::AppEntry &app);
    void requestIcon(const QString &source);

    void startNotifyServer();
    static bool sendNotify(const QString &app, const QString &title, const QString &body);

signals:
    void settingsChanged();
    void pinnedChanged();
    void notificationsChanged();
    void appsChanged();
    void iconsUpdated();

private:
    Store();
    void loadAll();
    void saveSettings();
    void saveApps();
    void saveStarred();
    void saveNotifs();
    static QJsonObject readObject(const QString &path);
    static QJsonArray readArray(const QString &path);
    static void writeJson(const QString &path, const QJsonDocument &doc);

    QString m_dir;
    QJsonObject m_settings;
    QJsonArray m_apps;
    QSet<QString> m_starred;
    QList<Notif> m_notifs;
    double m_seen = 0;
    QImage loadIconImage(const QString &source) const;
    QHash<QString, QPixmap> m_icons;
    QHash<QString, QPixmap> m_shell;
    QSet<QString> m_pending;
    QThreadPool m_pool;
    QTimer m_iconTimer;
    bool m_loading = false;
    qint64 m_appsTime = 0;
    qint64 m_settingsMtime = 0, m_appsMtime = 0;
    static QString s_dirOverride;
};
