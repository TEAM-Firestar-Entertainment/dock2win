#pragma once
#include <QColor>
#include <QJsonObject>

class QApplication;

namespace Theme {
extern QColor BarFill;
extern int Radius;

extern QColor Text, Muted, Accent, AccentText, Danger, Star, PopupBg, Border, IconBg, BarBg, HoverBg, Btn, BtnHover, AccentHover;

void apply(QApplication &app, const QJsonObject &settings);

}
