#include "hotkey.h"
#include "winapi.h"

#include <QHash>
#include <QRegularExpression>

namespace Hotkey {

const QStringList Mods = {"ctrl", "shift", "alt", "win"};

static const QHash<QString, int> &keys()
{
    static const QHash<QString, int> k = []() {
        QHash<QString, int> m;
        for (char c = 'a'; c <= 'z'; ++c) m.insert(QString(QChar(c)), c - 'a' + 'A');
        for (char c = '0'; c <= '9'; ++c) m.insert(QString(QChar(c)), c);
        for (int n = 1; n <= 24; ++n) m.insert(QString("f%1").arg(n), 0x6F + n);
        const QList<QPair<QString, int>> named = {
            {"space", 0x20}, {"tab", 0x09}, {"enter", 0x0D}, {"backspace", 0x08}, {"delete", 0x2E}, {"insert", 0x2D},
            {"home", 0x24}, {"end", 0x23}, {"pageup", 0x21}, {"pagedown", 0x22},
            {"left", 0x25}, {"up", 0x26}, {"right", 0x27}, {"down", 0x28},
            {";", 0xBA}, {"=", 0xBB}, {",", 0xBC}, {"-", 0xBD}, {".", 0xBE}, {"/", 0xBF}, {"`", 0xC0},
            {"[", 0xDB}, {"\\", 0xDC}, {"]", 0xDD}, {"'", 0xDE},
            {"esc", 0x1B}, {"printscreen", 0x2C},
            {"volumemute", 0xAD}, {"volumedown", 0xAE}, {"volumeup", 0xAF},
            {"nexttrack", 0xB0}, {"prevtrack", 0xB1}, {"stopmedia", 0xB2}, {"playpause", 0xB3}};
        for (const auto &p : named) m.insert(p.first, p.second);
        return m;
    }();
    return k;
}

bool split(const QString &text, bool lenient, QStringList *modsOut, QString *keyOut)
{
    QSet<QString> mods;
    QString key;
    for (QString part : text.toLower().split('+')) {
        part = part.trimmed();
        if (part == "control") part = "ctrl";
        else if (part == "windows") part = "win";
        if (Mods.contains(part)) mods.insert(part);
        else if (keys().contains(part) && key.isEmpty()) key = part;
        else return false;
    }
    if (key.isEmpty()) {
        if (!(lenient && !mods.isEmpty())) return false;
    } else if (!lenient && mods.isEmpty() && !QRegularExpression("^f\\d+$").match(key).hasMatch()) {
        return false;
    }
    QStringList ordered;
    for (const QString &m : Mods) if (mods.contains(m)) ordered << m;
    *modsOut = ordered;
    *keyOut = key;
    return true;
}

QString normalize(const QString &text, bool lenient)
{
    QStringList mods;
    QString key;
    if (!split(text, lenient, &mods, &key)) return QString();
    if (!key.isEmpty()) mods << key;
    return mods.join('+');
}

int vkOfKey(const QString &key) { return keys().value(key, -1); }

QString nameOfVk(int vk)
{
    for (auto it = keys().cbegin(); it != keys().cend(); ++it)
        if (it.value() == vk) return it.key();
    return QString();
}

QString comboText(const QSet<QString> &mods, const QString &key)
{
    QStringList parts;
    for (const QString &m : Mods) if (mods.contains(m)) parts << m;
    if (!key.isEmpty()) parts << key;
    return parts.join('+');
}

void send(const QString &text)
{
    QStringList mods;
    QString key;
    if (!split(text, true, &mods, &key)) return;
    std::vector<int> held;
    for (const QString &m : mods) {
        if (m == "ctrl") held.push_back(0x11);
        else if (m == "shift") held.push_back(0x10);
        else if (m == "alt") held.push_back(0x12);
        else if (m == "win") held.push_back(0x5B);
    }
    winapi::sendHotkey(held, key.isEmpty() ? -1 : vkOfKey(key));
}

}

bool KeyRecorder::start()
{
    if (m_on) return true;
    m_held.clear(); m_mods.clear(); m_key.clear();
    m_on = winapi::keyHookStart([this](int vk, bool down) { feed(vk, down); });
    return m_on;
}

void KeyRecorder::stop()
{
    if (!m_on) return;
    winapi::keyHookStop();
    m_on = false;
}

void KeyRecorder::feed(int vk, bool down)
{
    QString mod;
    if (vk == 0x10 || vk == 0xA0 || vk == 0xA1) mod = "shift";
    else if (vk == 0x11 || vk == 0xA2 || vk == 0xA3) mod = "ctrl";
    else if (vk == 0x12 || vk == 0xA4 || vk == 0xA5) mod = "alt";
    else if (vk == 0x5B || vk == 0x5C) mod = "win";
    const int token = mod.isEmpty() ? vk : -(1 + Hotkey::Mods.indexOf(mod));
    if (down) {
        m_held.insert(token);
        if (!mod.isEmpty()) m_mods.insert(mod);
        else if (m_key.isEmpty() && !Hotkey::nameOfVk(vk).isEmpty()) m_key = Hotkey::nameOfVk(vk);
        const QString text = Hotkey::comboText(m_mods, m_key);
        if (!text.isEmpty()) emit changed(text);
    } else {
        m_held.remove(token);
        if (m_held.isEmpty()) {
            const QString text = Hotkey::comboText(m_mods, m_key);
            m_mods.clear();
            m_key.clear();
            if (!text.isEmpty()) emit done(text);
        }
    }
}
