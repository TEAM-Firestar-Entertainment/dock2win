#pragma once
#include <QHash>
#include <QList>
#include <QObject>
#include <QPointer>
#include <functional>

class NotifWatcher;
class NativeBanner;
#include <QTimer>
class ToastPopup;

class NotificationCenter : public QObject
{
    Q_OBJECT
public:
    explicit NotificationCenter(QObject *parent = nullptr);
    ~NotificationCenter() override;

    void configure();
    void notify(const QString &app, const QString &title, const QString &body);
    void showTest();
    void setTopInset(std::function<int()> fn) { m_topInset = std::move(fn); }
    void dismiss(ToastPopup *p);
    int seconds() const { return m_seconds; }
    bool showApp() const { return m_showApp; }
    bool showTitle() const { return m_showTitle; }
    bool showBody() const { return m_showBody; }
    static QString prettyApp(const QString &aumid);

private:
    void onToast(const QString &aumid, const QString &title, const QString &body);
    QPoint target(int index) const;
    QString appName(const QString &aumid) const;

    void pump();
    void startNative();

    NotifWatcher *m_watcher;
    NativeBanner *m_native;
    struct Pending { QString aumid, title, body; qint64 at; };
    QList<Pending> m_pending;
    QHash<QString, QString> m_names;
    QTimer m_pump;
    bool m_hideNative = true, m_warnedAccess = false;
    QList<ToastPopup *> m_popups;
    QHash<QString, qint64> m_recent;
    std::function<int()> m_topInset;
    int m_seconds = 5;
    bool m_showApp = true, m_showTitle = true, m_showBody = true, m_enabled = false;
    qint64 m_testSeen = -1;
};
