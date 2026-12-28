#pragma once
#include <QJsonArray>
#include <QJsonObject>
#include <QList>
#include <QString>

struct CustomButton
{
    QString id, title, icon, side, action, value;
};

namespace CustomButtons {
constexpr int Max = 8;
QList<CustomButton> clean(const QJsonArray &raw);
QJsonObject toJson(const CustomButton &b);
QList<CustomButton> load();
void run(const CustomButton &b);
bool isAddress(const QString &text);
QString expandVars(const QString &text);
QString importIcon(const QString &src, const QString &entryId);
}

struct ToolButtonSpec { QString key, title, description; };
QList<ToolButtonSpec> toolButtonRegistry();
