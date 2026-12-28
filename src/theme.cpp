#include "theme.h"

#include "metrics.h"
#include <QApplication>
#include <QFile>
#include <QMap>
#include <QRegularExpression>
#include <QStringList>
#include <algorithm>

namespace Theme {

QColor Text(0xff, 0xff, 0xff), Muted(0x85, 0x88, 0x8f), Accent(0xe8, 0xed, 0xf7),
       AccentText(0, 0, 0), Danger(0xe5, 0x53, 0x4b), Star(0xf5, 0xc5, 0x18),
       PopupBg(0x0f, 0x15, 0x23), Border(0x26, 0x32, 0x4a), IconBg(0x3a, 0x3a, 0x3a), BarBg(0x0b, 0x11, 0x1f),
       HoverBg(0x1e, 0x29, 0x3d), Btn(0x2a, 0x2d, 0x3a), BtnHover(0x3a, 0x40, 0x55), AccentHover(0xff, 0xff, 0xff);

QColor BarFill(0x0b, 0x11, 0x1f);
int Radius = 14;

namespace {

const QMap<QString, QString> kDark = {
    {"accent", "#e8edf7"}, {"bar_bg", "#0b111f"}, {"icon_bg", "#3a3a3a"}, {"hover_bg", "#1e293d"},
    {"text", "#ffffff"},   {"border", "#26324a"}, {"separator", "#26324a"},
};

QString normalizeHex(const QString &value)
{
    QString v = value.trimmed();
    if (!v.startsWith('#')) v.prepend('#');
    static const QRegularExpression short3("^#[0-9a-fA-F]{3}$"), full6("^#[0-9a-fA-F]{6}$");
    if (short3.match(v).hasMatch())
        v = QString("#%1%1%2%2%3%3").arg(v[1]).arg(v[2]).arg(v[3]);
    return full6.match(v).hasMatch() ? v.toLower() : QString();
}

QColor mixColors(const QColor &a, const QColor &b, double t)
{
    auto m = [t](int x, int y) { return int(qRound(x + (y - x) * t)); };
    return QColor(m(a.red(), b.red()), m(a.green(), b.green()), m(a.blue(), b.blue()));
}

double luminance(const QColor &c)
{
    return (0.299 * c.red() + 0.587 * c.green() + 0.114 * c.blue()) / 255.0;
}

QString rgba(const QColor &c, int alpha = 255)
{
    return QString("rgba(%1, %2, %3, %4)").arg(c.red()).arg(c.green()).arg(c.blue()).arg(alpha);
}

int clampInt(const QJsonValue &v, int lo, int hi, int def)
{
    return v.isDouble() ? qBound(lo, int(qRound(v.toDouble())), hi) : def;
}

}

void apply(QApplication &app, const QJsonObject &settings)
{
    QMap<QString, QString> colors = kDark;
    const QJsonObject saved = settings.value("theme").toObject();
    for (auto it = colors.begin(); it != colors.end(); ++it) {
        const QString v = normalizeHex(saved.value(it.key()).toString());
        if (!v.isEmpty()) it.value() = v;
    }

    const QColor text(colors["text"]), accent(colors["accent"]), barBg(colors["bar_bg"]);
    QColor popup = mixColors(barBg, text, 0.04);
    if (popup.name() == "#010101") popup = QColor("#020202");
    const QColor muted = mixColors(barBg, text, 0.5);
    const QColor btn = mixColors(popup, accent, 0.18);
    const QColor btnHover = mixColors(popup, accent, 0.32);
    const bool light = luminance(accent) > 0.5;
    const QColor accentHover = mixColors(accent, light ? QColor("#000000") : QColor("#ffffff"), 0.2);
    const QColor accentText = light ? QColor("#000000") : QColor("#ffffff");
    const QColor hover(colors["hover_bg"]);

    Text = text; Muted = muted; Accent = accent; AccentText = accentText;
    HoverBg = hover; Btn = btn; BtnHover = btnHover; AccentHover = accentHover;
    PopupBg = popup; Border = QColor(colors["border"]); IconBg = QColor(colors["icon_bg"]); BarBg = QColor(colors["bar_bg"]);
    Metrics::setScale(clampInt(settings.value("taskbar_scale"), 75, 150, 100));
    const double k = Metrics::k();

    const int cr = clampInt(settings.value("corner_radius"), 0, 20, 14);
    const int opacity = clampInt(settings.value("bar_opacity"), 60, 100, 100);

    Radius = cr;
    BarFill = BarBg;
    BarFill.setAlpha(opacity * 255 / 100);

    const QMap<QString, QString> t = {
        {"@text", text.name()}, {"@muted", muted.name()},
        {"@accent_hover", accentHover.name()}, {"@accent_text", accentText.name()},
        {"@accent", accent.name()}, {"@danger", Danger.name()},
        {"@bar_bg", rgba(QColor(colors["bar_bg"]), opacity * 255 / 100)},
        {"@popup_bg", rgba(popup, 250)},
        {"@screen_bg", rgba(popup, 244)},
        {"@border", colors["border"]}, {"@separator", colors["separator"]},
        {"@hover", hover.name()},
        {"@pressed", mixColors(hover, text, 0.12).name()},
        {"@btn_hover", btnHover.name()}, {"@btn", btn.name()},
        {"@field", mixColors(popup, text, 0.06).name()},
        {"@icon_bg", colors["icon_bg"]},
        {"@r_popup", QString("%1px").arg(qMax(4, cr))},
        {"@r_row",   QString("%1px").arg(qMax(3, qRound(cr * 0.75)))},
        {"@r_btn",   QString("%1px").arg(qMax(3, qRound(cr * 0.6)))},
        {"@r_tip",   QString("%1px").arg(qMax(3, qRound(cr * 0.55)))},
        {"@fs_time", QString("%1px").arg(qRound(13 * k))},
        {"@fs_date", QString("%1px").arg(qRound(11 * k))},
        {"@r_tile",  QString("%1px").arg(qMax(4, qRound(cr * 0.9)))},
    };

    QFile f(":/style.qss");
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text))
        return;
    QString qss = QString::fromUtf8(f.readAll());
    QStringList keys = t.keys();
    std::sort(keys.begin(), keys.end(), [](const QString &a, const QString &b) { return a.size() > b.size(); });
    for (const QString &k : keys)
        qss.replace(k, t.value(k));

    app.setStyle("Fusion");
    app.setStyleSheet(qss);
}

}
