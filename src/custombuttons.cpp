#include "custombuttons.h"
#include "hotkey.h"
#include "store.h"
#include "system.h"

#include <QDateTime>
#include <QDir>
#include <QImage>
#include <QPainter>
#include <QProcessEnvironment>
#include <QRegularExpression>
#include <QSet>
#include <QUuid>

namespace CustomButtons {

QList<CustomButton> clean(const QJsonArray &raw)
{
    QList<CustomButton> out;
    QSet<QString> used;
    for (const QJsonValue &v : raw) {
        if (!v.isObject() || out.size() >= Max) continue;
        const QJsonObject o = v.toObject();
        const QString title = o.value("title").toString().trimmed();
        const QString action = o.value("action").toString();
        QString target = o.value("value").toString().trimmed();
        if (title.isEmpty() || (action != "keys" && action != "app") || target.isEmpty()) continue;
        if (action == "keys") {
            target = Hotkey::normalize(target, true);
            if (target.isEmpty()) continue;
        }
        QString ident = o.value("id").toString();
        while (ident.isEmpty() || used.contains(ident))
            ident = QUuid::createUuid().toString(QUuid::Id128).left(8);
        used.insert(ident);
        const QString side = o.value("side").toString() == "left" ? "left" : "right";
        out.append({ident, title.left(40), o.value("icon").toString(), side, action, target});
    }
    return out;
}

QJsonObject toJson(const CustomButton &b)
{
    return {{"id", b.id}, {"title", b.title}, {"icon", b.icon}, {"side", b.side}, {"action", b.action}, {"value", b.value}};
}

QList<CustomButton> load()
{
    return clean(Store::i().settings().value("custom_buttons").toArray());
}

bool isAddress(const QString &text)
{
    static const QRegularExpression scheme("^[A-Za-z][A-Za-z0-9+.\\-]+:");
    return scheme.match(text).hasMatch();
}

QString expandVars(const QString &text)
{
    const QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    QString out = text;
    static const QRegularExpression re("%([^%]+)%");
    auto it = re.globalMatch(text);
    while (it.hasNext()) {
        const auto m = it.next();
        if (env.contains(m.captured(1)))
            out.replace(m.captured(0), env.value(m.captured(1)));
    }
    return out;
}

void run(const CustomButton &b)
{
    if (b.action == "keys") Hotkey::send(b.value);
    else Sys::launch(expandVars(b.value));
}

QString importIcon(const QString &src, const QString &entryId)
{
    QImage img(src);
    if (img.isNull()) return QString();
    img = img.convertToFormat(QImage::Format_ARGB32);
    const int side = qMax(img.width(), img.height());
    QImage square(side, side, QImage::Format_ARGB32);
    square.fill(Qt::transparent);
    QPainter p(&square);
    p.drawImage((side - img.width()) / 2, (side - img.height()) / 2, img);
    p.end();
    square = square.scaled(256, 256, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    const QString dir = Store::i().dataDir() + "/icons";
    QDir().mkpath(dir);
    const QString out = QString("%1/%2_custom_%3.png").arg(dir, entryId).arg(QDateTime::currentMSecsSinceEpoch());
    return square.save(out) ? out : QString();
}

}

QList<ToolButtonSpec> toolButtonRegistry()
{
    return {};
}
