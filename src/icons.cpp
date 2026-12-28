#include "icons.h"
#include "theme.h"

#include <QFont>
#include <QGuiApplication>
#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>
#include <QPolygonF>
#include <QtMath>

namespace {

qreal dprFor()
{
    return qMax<qreal>(2.0, qGuiApp ? qGuiApp->devicePixelRatio() : 2.0);
}

QPixmap blank(int w, int h)
{
    const qreal dpr = dprFor();
    QPixmap pm(qCeil(w * dpr), qCeil(h * dpr));
    pm.setDevicePixelRatio(dpr);
    pm.fill(Qt::transparent);
    return pm;
}

QPen stroke(const QColor &c, qreal w)
{
    return QPen(c, w, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
}

QPolygonF poly(std::initializer_list<QPointF> pts) { return QPolygonF(QList<QPointF>(pts)); }

void paintKind(QPainter &p, Icons::Kind kind, const QColor &c, int level, bool flag)
{
    p.setPen(Qt::NoPen);
    p.setBrush(c);

    switch (kind) {
    case Icons::Grid:
        for (int i = 0; i < 3; ++i)
            for (int j = 0; j < 3; ++j)
                p.drawRoundedRect(QRectF(.13 + i * .28, .13 + j * .28, .2, .2), .06, .06);
        break;

    case Icons::Dots:
        for (int i = 0; i < 3; ++i)
            p.drawEllipse(QPointF(.22 + i * .28, .5), .095, .095);
        break;

    case Icons::Gear:
        for (int i = 0; i < 8; ++i) {
            p.save();
            p.translate(.5, .5);
            p.rotate(i * 45);
            p.drawRoundedRect(QRectF(-.075, -.47, .15, .2), .04, .04);
            p.restore();
        }
        p.drawEllipse(QPointF(.5, .5), .33, .33);
        p.setCompositionMode(QPainter::CompositionMode_Clear);
        p.drawEllipse(QPointF(.5, .5), .13, .13);
        break;

    case Icons::Tune: {
        const qreal ys[3] = {.26, .5, .74};
        const qreal xs[3] = {.68, .34, .62};
        for (int k = 0; k < 3; ++k) {
            p.setPen(stroke(c, .075));
            p.drawLine(QPointF(.14, ys[k]), QPointF(.86, ys[k]));
            p.setPen(Qt::NoPen);
            p.setCompositionMode(QPainter::CompositionMode_Clear);
            p.drawEllipse(QPointF(xs[k], ys[k]), .15, .15);
            p.setCompositionMode(QPainter::CompositionMode_SourceOver);
            p.drawEllipse(QPointF(xs[k], ys[k]), .105, .105);
        }
        break;
    }

    case Icons::Wifi: {
        p.setBrush(Qt::NoBrush);
        const qreal cx = .5, cy = .8;
        const qreal radii[3] = {.2, .38, .56};
        for (int i = 0; i < 3; ++i) {
            QColor col = c;
            if (i >= level) col.setAlpha(75);
            p.setPen(stroke(col, .085));
            const qreal r = radii[i];
            p.drawArc(QRectF(cx - r, cy - r, 2 * r, 2 * r), 45 * 16, 90 * 16);
        }
        p.setPen(Qt::NoPen);
        p.setBrush(c);
        p.drawEllipse(QPointF(cx, cy), .065, .065);
        break;
    }

    case Icons::Speaker: {
        QPainterPath body;
        body.moveTo(.1, .4);  body.lineTo(.27, .4);  body.lineTo(.46, .22);
        body.lineTo(.46, .78); body.lineTo(.27, .6); body.lineTo(.1, .6);
        body.closeSubpath();
        p.setPen(stroke(c, .04));
        p.drawPath(body);
        p.setBrush(Qt::NoBrush);
        if (!flag && level > 0) {
            for (int i = 0; i < level && i < 2; ++i) {
                const qreal r = .2 + i * .15;
                p.setPen(stroke(c, .075));
                p.drawArc(QRectF(.46 - r, .5 - r, 2 * r, 2 * r), -45 * 16, 90 * 16);
            }
        } else {
            p.setPen(stroke(c, .075));
            p.drawLine(QPointF(.6, .38), QPointF(.82, .62));
            p.drawLine(QPointF(.82, .38), QPointF(.6, .62));
        }
        break;
    }

    case Icons::Battery: {
        p.setPen(stroke(c, .06));
        p.setBrush(Qt::NoBrush);
        p.drawRoundedRect(QRectF(.08, .3, .78, .4), .1, .1);
        p.setPen(Qt::NoPen);
        p.setBrush(c);
        p.drawRoundedRect(QRectF(.89, .43, .05, .14), .025, .025);
        const QColor fill = level <= 20 ? Theme::Danger : c;
        const qreal w = (.78 - .14) * qBound(0, level, 100) / 100.0;
        p.setBrush(fill);
        p.drawRoundedRect(QRectF(.14, .36, qMax<qreal>(.04, w), .28), .05, .05);
        if (flag) {
            QPainterPath bolt;
            bolt.addPolygon(poly({{.54, .22}, {.36, .53}, {.48, .53}, {.44, .78}, {.64, .46}, {.52, .46}}));
            bolt.closeSubpath();
            p.setCompositionMode(QPainter::CompositionMode_Clear);
            p.setPen(stroke(Qt::black, .06));
            p.setBrush(Qt::black);
            p.drawPath(bolt);
            p.setCompositionMode(QPainter::CompositionMode_SourceOver);
            p.setPen(Qt::NoPen);
            p.setBrush(c);
            p.drawPath(bolt);
        }
        break;
    }

    case Icons::Bell: {
        QPainterPath b;
        b.moveTo(.2, .7);
        b.cubicTo(.3, .62, .3, .5, .3, .42);
        b.cubicTo(.3, .27, .4, .2, .5, .2);
        b.cubicTo(.6, .2, .7, .27, .7, .42);
        b.cubicTo(.7, .5, .7, .62, .8, .7);
        b.closeSubpath();
        p.drawPath(b);
        p.drawRoundedRect(QRectF(.16, .66, .68, .08), .04, .04);
        p.drawEllipse(QRectF(.41, .78, .18, .12));
        p.drawEllipse(QRectF(.46, .1, .08, .08));
        if (level > 0) {
            p.setCompositionMode(QPainter::CompositionMode_Clear);
            p.drawEllipse(QPointF(.76, .26), .21, .21);
            p.setCompositionMode(QPainter::CompositionMode_SourceOver);
            p.setBrush(Theme::Danger);
            p.drawEllipse(QPointF(.76, .26), .15, .15);
        }
        break;
    }

    case Icons::Chevron: {
        p.translate(.5, .5);
        p.rotate(level * 90);
        p.translate(-.5, -.5);
        QPainterPath path;
        path.moveTo(.27, .6); path.lineTo(.5, .38); path.lineTo(.73, .6);
        p.setPen(stroke(c, .095));
        p.setBrush(Qt::NoBrush);
        p.drawPath(path);
        break;
    }

    case Icons::Search:
        p.setPen(stroke(c, .085));
        p.setBrush(Qt::NoBrush);
        p.drawEllipse(QPointF(.44, .44), .24, .24);
        p.drawLine(QPointF(.62, .62), QPointF(.82, .82));
        break;

    case Icons::Close:
        p.setPen(stroke(c, .09));
        p.drawLine(QPointF(.28, .28), QPointF(.72, .72));
        p.drawLine(QPointF(.72, .28), QPointF(.28, .72));
        break;

    case Icons::Check: {
        QPainterPath path;
        path.moveTo(.22, .54); path.lineTo(.42, .74); path.lineTo(.78, .32);
        p.setPen(stroke(c, .1));
        p.setBrush(Qt::NoBrush);
        p.drawPath(path);
        break;
    }

    case Icons::Lock:
        p.drawRoundedRect(QRectF(.24, .46, .52, .36), .08, .08);
        p.setPen(stroke(c, .075));
        p.setBrush(Qt::NoBrush);
        p.drawArc(QRectF(.34, .2, .32, .4), 0, 180 * 16);
        break;

    case Icons::Sun:
        p.drawEllipse(QPointF(.5, .5), .2, .2);
        p.setPen(stroke(c, .075));
        for (int k = 0; k < 8; ++k) {
            p.save();
            p.translate(.5, .5);
            p.rotate(k * 45);
            p.drawLine(QPointF(0, -.33), QPointF(0, -.45));
            p.restore();
        }
        break;

    case Icons::Star: {
        QPolygonF star;
        for (int i = 0; i < 10; ++i) {
            const qreal a = -M_PI / 2 + i * M_PI / 5;
            const qreal r = (i % 2 == 0) ? .46 : .46 * .45;
            star << QPointF(.5 + qCos(a) * r, .53 + qSin(a) * r);
        }
        p.setPen(stroke(c, .04));
        p.drawPolygon(star);
        break;
    }
    }
}

}

namespace Icons {

QPixmap pixmap(Kind kind, int px, const QColor &color, int level, bool flag)
{
    QPixmap pm = blank(px, px);
    QPainter p(&pm);
    p.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
    p.scale(px, px);
    paintKind(p, kind, color, level, flag);
    return pm;
}

QIcon icon(Kind kind, int px, const QColor &color, int level, bool flag)
{
    return QIcon(pixmap(kind, px, color, level, flag));
}

QPixmap trayStrip(int px, int gap, const QColor &color)
{
    QPixmap pm = blank(3 * px + 2 * gap, px);
    QPainter p(&pm);
    p.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
    p.drawPixmap(0, 0, pixmap(Wifi, px, color, 3));
    p.drawPixmap(px + gap, 0, pixmap(Speaker, px, color, 2));
    p.drawPixmap(2 * (px + gap), 0, pixmap(Battery, px, color, 82, true));
    return pm;
}

QPixmap appIcon(AppKind kind, int px)
{
    struct G { const char *a, *b; };
    static const G grad[] = {
        {"#ffb454", "#ff7a33"}, {"#4fa8ff", "#3568f0"}, {"#3d4252", "#1a1d26"},
        {"#7a66ff", "#a05bf0"}, {"#ff6a95", "#ff3b66"}, {"#5de3a4", "#18b676"},
        {"#ffd36a", "#ff7aa8"}, {"#ffe86b", "#ffc23a"}, {"#5eb0ff", "#7b6bff"},
    };
    const G &g = grad[kind];

    QPixmap pm = blank(px, px);
    QPainter p(&pm);
    p.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
    p.scale(px, px);

    const QRectF sq(.03, .03, .94, .94);
    QLinearGradient lg(0, 0, 1, 1);
    lg.setColorAt(0, g.a);
    lg.setColorAt(1, g.b);
    p.setPen(Qt::NoPen);
    p.setBrush(lg);
    p.drawRoundedRect(sq, .26, .26);
    QLinearGradient gloss(0, 0, 0, 1);
    gloss.setColorAt(0, QColor(255, 255, 255, 70));
    gloss.setColorAt(.55, QColor(255, 255, 255, 0));
    p.setBrush(gloss);
    p.drawRoundedRect(sq, .26, .26);

    const QColor w(255, 255, 255, 240);
    p.setBrush(w);
    switch (kind) {
    case Files:
        p.drawRoundedRect(QRectF(.2, .27, .28, .14), .04, .04);
        p.drawRoundedRect(QRectF(.2, .34, .6, .4), .06, .06);
        break;
    case Browser:
        p.setBrush(Qt::NoBrush);
        p.setPen(stroke(w, .055));
        p.drawEllipse(QPointF(.5, .5), .27, .27);
        p.drawEllipse(QPointF(.5, .5), .11, .27);
        p.drawLine(QPointF(.23, .5), QPointF(.77, .5));
        break;
    case Terminal: {
        const QColor green("#7dffb0");
        p.setBrush(Qt::NoBrush);
        p.setPen(stroke(green, .06));
        QPainterPath ch; ch.moveTo(.3, .36); ch.lineTo(.46, .5); ch.lineTo(.3, .64);
        p.drawPath(ch);
        p.drawLine(QPointF(.54, .66), QPointF(.72, .66));
        break;
    }
    case Code: {
        p.setBrush(Qt::NoBrush);
        p.setPen(stroke(w, .06));
        QPainterPath l; l.moveTo(.38, .34); l.lineTo(.24, .5); l.lineTo(.38, .66);
        QPainterPath r; r.moveTo(.62, .34); r.lineTo(.76, .5); r.lineTo(.62, .66);
        p.drawPath(l); p.drawPath(r);
        p.drawLine(QPointF(.54, .3), QPointF(.46, .7));
        break;
    }
    case Music:
        p.drawEllipse(QPointF(.38, .68), .1, .08);
        p.drawEllipse(QPointF(.64, .62), .1, .08);
        p.setPen(stroke(w, .06));
        p.drawLine(QPointF(.47, .68), QPointF(.47, .32));
        p.drawLine(QPointF(.73, .62), QPointF(.73, .28));
        p.setPen(Qt::NoPen);
        p.drawPolygon(poly({{.47, .32}, {.73, .26}, {.73, .36}, {.47, .42}}));
        break;
    case Chat:
        p.drawRoundedRect(QRectF(.2, .26, .6, .42), .13, .13);
        p.drawPolygon(poly({{.32, .6}, {.32, .8}, {.52, .64}}));
        break;
    case Photos:
        p.setBrush(Qt::NoBrush);
        p.setPen(stroke(w, .05));
        p.drawRoundedRect(QRectF(.2, .24, .6, .52), .07, .07);
        p.setPen(Qt::NoPen);
        p.setBrush(w);
        p.drawEllipse(QPointF(.64, .4), .06, .06);
        p.drawPolygon(poly({{.24, .72}, {.42, .48}, {.54, .64}, {.64, .53}, {.76, .72}}));
        break;
    case Notes:
        p.drawRoundedRect(QRectF(.26, .2, .48, .6), .07, .07);
        p.setPen(stroke(QColor(g.b).darker(130), .045));
        p.drawLine(QPointF(.35, .38), QPointF(.65, .38));
        p.drawLine(QPointF(.35, .5), QPointF(.65, .5));
        p.drawLine(QPointF(.35, .62), QPointF(.54, .62));
        break;
    case Mail: {
        p.setBrush(Qt::NoBrush);
        p.setPen(stroke(w, .05));
        p.drawRoundedRect(QRectF(.2, .3, .6, .42), .07, .07);
        QPainterPath v; v.moveTo(.23, .35); v.lineTo(.5, .55); v.lineTo(.77, .35);
        p.drawPath(v);
        break;
    }
    }
    return pm;
}

QPixmap discLetterIcon(const QString &text, int px)
{
    const QString letter = text.trimmed().isEmpty() ? "?" : text.trimmed().left(1).toUpper();
    QPixmap pm = blank(px, px);
    QPainter p(&pm);
    p.setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing);
    p.setPen(Qt::NoPen);
    p.setBrush(Theme::IconBg);
    p.drawEllipse(QRectF(0.5, 0.5, px - 1, px - 1));
    QFont f;
    f.setPixelSize(qRound(px * 0.5));
    f.setBold(true);
    p.setFont(f);
    p.setPen(Theme::Text);
    p.drawText(QRectF(0, 0, px, px), Qt::AlignCenter, letter);
    return pm;
}

QPixmap letterIcon(const QString &name, int px)
{
    const QString letter = name.isEmpty() ? "?" : name.left(1).toUpper();
    const int hue = int(qHash(name) % 360);
    QPixmap pm = blank(px, px);
    QPainter p(&pm);
    p.setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing);
    QLinearGradient lg(0, 0, px, px);
    lg.setColorAt(0, QColor::fromHsv(hue, 120, 235));
    lg.setColorAt(1, QColor::fromHsv((hue + 25) % 360, 190, 170));
    p.setPen(Qt::NoPen);
    p.setBrush(lg);
    p.drawEllipse(QRectF(0.5, 0.5, px - 1, px - 1));
    QFont f;
    f.setPixelSize(qRound(px * 0.48));
    f.setBold(true);
    p.setFont(f);
    p.setPen(QColor(255, 255, 255, 240));
    p.drawText(QRectF(0, 0, px, px), Qt::AlignCenter, letter);
    return pm;
}

}
