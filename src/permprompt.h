#pragma once
#include <QList>
#include <QMap>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QStringList>
#include <QThread>

namespace Perm {

struct Entry
{
    QString capability, subkey, app, value;
    quint64 lastStart = 0;
    bool test = false;
};

struct CapStyle { QString emoji, label, accent; };

extern const QStringList Capabilities;
CapStyle styleFor(const QString &capability);
QString appName(const QString &app);

QMap<QString, QString> loadChoices();
void saveChoices(const QMap<QString, QString> &choices);
QString choice(const QString &capability, const QString &app);
void setChoice(const QString &capability, const QString &app, const QString &decision);

QList<Entry> entries(const QString &capability);
QString safeDeny(const Entry &entry, bool kill);
QString lastTimeText(quint64 filetime);

}

class PermissionPrompt : public QObject
{
    Q_OBJECT
public:
    explicit PermissionPrompt(QObject *parent = nullptr);
    ~PermissionPrompt() override;
    void configure();
    void showTest();
    static void notifyError(const QString &text);

private:
    class Card;
    void push(const Perm::Entry &entry);
    void next();
    void start();
    void stop();

    QThread *m_thread = nullptr;
    QList<Perm::Entry> m_waiting;
    QStringList m_pendingKeys;
    QPointer<Card> m_current;
    bool m_enabled = false;
    qint64 m_testSeen = -1;
    bool m_kill = false;
};
