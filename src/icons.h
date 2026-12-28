#pragma once
#include <QColor>
#include <QIcon>
#include <QPixmap>

namespace Icons {

enum Kind { Grid, Gear, Tune, Wifi, Speaker, Battery, Bell, Chevron, Search, Close, Check, Lock, Star, Dots, Sun };
enum AppKind { Files, Browser, Terminal, Code, Music, Chat, Photos, Notes, Mail };

QPixmap pixmap(Kind kind, int px, const QColor &color, int level = 0, bool flag = false);
QIcon   icon(Kind kind, int px, const QColor &color, int level = 0, bool flag = false);

QPixmap appIcon(AppKind kind, int px);
QPixmap letterIcon(const QString &name, int px);
QPixmap discLetterIcon(const QString &text, int px);
QPixmap trayStrip(int px, int gap, const QColor &color);

}
