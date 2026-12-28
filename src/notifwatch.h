#pragma once
#include <QObject>
#include <QString>
#include <QThread>

class NotifWatcher : public QObject
{
    Q_OBJECT
public:
    explicit NotifWatcher(QObject *parent = nullptr);
    ~NotifWatcher() override;
    void start();
    void stop();
    bool running() const { return m_thread != nullptr; }
    static QString databasePath();
    static bool parseToast(const QByteArray &payload, QString *title, QString *body);

signals:
    void toast(const QString &aumid, const QString &title, const QString &body);

private:
    QThread *m_thread = nullptr;
};
