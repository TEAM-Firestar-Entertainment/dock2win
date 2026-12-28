#pragma once
#include <QObject>
#include <QSet>
#include <QString>
#include <QStringList>

namespace Hotkey {
extern const QStringList Mods;
bool    split(const QString &text, bool lenient, QStringList *mods, QString *key);
QString normalize(const QString &text, bool lenient = false);
int     vkOfKey(const QString &key);
QString nameOfVk(int vk);
void    send(const QString &text);
QString comboText(const QSet<QString> &mods, const QString &key);
}

class KeyRecorder : public QObject
{
    Q_OBJECT
public:
    explicit KeyRecorder(QObject *parent = nullptr) : QObject(parent) {}
    ~KeyRecorder() override { stop(); }
    bool start();
    void stop();
    bool recording() const { return m_on; }
    void feed(int vk, bool down);
signals:
    void changed(const QString &text);
    void done(const QString &text);
private:
    bool m_on = false;
    QSet<int> m_held;
    QSet<QString> m_mods;
    QString m_key;
};
