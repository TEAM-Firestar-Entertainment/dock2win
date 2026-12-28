#include "settingswindow.h"
#include "custombuttons.h"
#include "hotkey.h"
#include "permprompt.h"
#include "icons.h"
#include "store.h"
#include "theme.h"
#include "widgets.h"

#include <QApplication>
#include <QColorDialog>
#include <QComboBox>
#include <QCryptographicHash>
#include <QUuid>
#include <QDateTime>
#include <QDialog>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QRegularExpression>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QSlider>
#include <QSpinBox>
#include <QStackedWidget>
#include <QTimer>
#include <QVBoxLayout>

namespace {

const QStringList kThemeKeys = {"accent", "bar_bg", "icon_bg", "hover_bg", "text", "border", "separator"};
const QMap<QString, QPair<QString, QString>> kThemeLabels = {
    {"accent", {"Accent color", "Sliders, buttons and highlights."}},
    {"bar_bg", {"Bar background", "The taskbar itself."}},
    {"icon_bg", {"Icon background", "The disc behind app icons."}},
    {"hover_bg", {"Hover background", "Highlight under the hovered icon or row."}},
    {"text", {"Text", "Clock, tooltips and menu text."}},
    {"border", {"Border", "Bar edge and menu outlines."}},
    {"separator", {"Separator", "Divider lines inside menus."}},
};

QMap<QString, QMap<QString, QString>> presets()
{
    auto p = [](const char *a, const char *b, const char *i, const char *h, const char *t, const char *bo, const char *s) {
        return QMap<QString, QString>{{"accent", a}, {"bar_bg", b}, {"icon_bg", i}, {"hover_bg", h}, {"text", t}, {"border", bo}, {"separator", s}};
    };
    return {
        {"Dark", p("#e8edf7", "#0b111f", "#3a3a3a", "#1e293d", "#ffffff", "#26324a", "#26324a")},
        {"Light", p("#2563eb", "#f3f4f6", "#d1d5db", "#e2e5eb", "#1f2937", "#d1d5db", "#d9dce2")},
        {"AMOLED Black", p("#e6e6e6", "#000000", "#1c1c1c", "#161616", "#ffffff", "#1f1f1f", "#1a1a1a")},
        {"Nord", p("#88c0d0", "#2e3440", "#434c5e", "#3b4252", "#eceff4", "#4c566a", "#434c5e")},
        {"Dracula", p("#bd93f9", "#282a36", "#44475a", "#343746", "#f8f8f2", "#44475a", "#44475a")},
        {"Catppuccin", p("#cba6f7", "#1e1e2e", "#45475a", "#313244", "#cdd6f4", "#45475a", "#313244")},
        {"Gruvbox", p("#fabd2f", "#282828", "#504945", "#3c3836", "#ebdbb2", "#504945", "#3c3836")},
    };
}
const QStringList kPresetOrder = {"Dark", "Light", "AMOLED Black", "Nord", "Dracula", "Catppuccin", "Gruvbox"};

QString unsupported(const QString &desc)
{
    return desc + "  (Not available in the Qt version yet.)";
}

void saveSoon(QObject *owner, const QString &key, const QJsonValue &value)
{
    static QHash<QString, QTimer *> timers;
    QTimer *t = timers.value(key);
    if (!t) {
        t = new QTimer(owner);
        t->setSingleShot(true);
        t->setInterval(140);
        timers.insert(key, t);
        QObject::connect(owner, &QObject::destroyed, [key]() { timers.remove(key); });
    }
    t->disconnect();
    QObject::connect(t, &QTimer::timeout, [key, value]() { Store::i().setSetting(key, value); });
    t->start();
}

}

QFrame *SettingsWindow::row(QBoxLayout *into, const QString &title, const QString &desc, bool enabled)
{
    auto *f = new QFrame;
    f->setObjectName("SettingRow");
    auto *h = new QHBoxLayout(f);
    h->setContentsMargins(16, 12, 16, 12);
    h->setSpacing(16);
    auto *texts = new QVBoxLayout;
    texts->setSpacing(2);
    texts->addWidget(makeLabel(title, "RowName"));
    auto *d = makeLabel(enabled ? desc : unsupported(desc), "Muted");
    d->setWordWrap(true);
    d->setAlignment(Qt::AlignLeft | Qt::AlignTop);
    texts->addWidget(d);
    h->addLayout(texts, 1);
    f->setEnabled(enabled);
    into->addWidget(f);
    return f;
}

void SettingsWindow::section(QBoxLayout *into, const QString &title)
{
    auto *l = makeLabel(title, "Section");
    l->setContentsMargins(2, 14, 0, 2);
    into->addWidget(l);
}

QFrame *SettingsWindow::addSwitch(QBoxLayout *into, const QString &key, bool def, const QString &title,
                               const QString &desc, bool enabled)
{
    QFrame *f = row(into, title, desc, enabled);
    auto *sw = new Switch(Store::i().flag(key, def));
    static_cast<QHBoxLayout *>(f->layout())->addWidget(sw, 0, Qt::AlignVCenter);
    connect(sw, &QAbstractButton::toggled, this, [key](bool v) { Store::i().setSetting(key, v); });
    m_syncs << [sw, key, def]() {
        const QSignalBlocker block(sw);
        sw->setChecked(Store::i().flag(key, def));
        sw->update();
    };
    return f;
}

void SettingsWindow::enableWhen(QFrame *f, std::function<bool()> rule)
{
    auto apply = [f, rule]() { f->setEnabled(rule()); };
    apply();
    m_syncs << apply;
}

void SettingsWindow::sync()
{
    for (const auto &fn : std::as_const(m_syncs)) fn();
    const QJsonObject t = theme();
    for (const auto &pr : std::as_const(m_colorEdits))
        if (auto *e = qobject_cast<QLineEdit *>(pr.second))
            if (!e->hasFocus()) e->setText(t.value(pr.first).toString());
    if (auto *combo = qobject_cast<QComboBox *>(m_presetCombo)) {
        const QString cur = Store::i().str("theme_preset", "Dark");
        combo->setCurrentText(kPresetOrder.contains(cur) ? cur : "Custom");
    }
}

QFrame *SettingsWindow::addSegments(QBoxLayout *into, const QString &key, const QString &title, const QString &desc,
                                 const QList<Opt> &opts, const QVariant &def, bool enabled)
{
    QFrame *f = row(into, title, desc, enabled);
    auto *host = new QWidget;
    auto *h = new QHBoxLayout(host);
    h->setContentsMargins(0, 0, 0, 0);
    h->setSpacing(4);
    const QJsonValue stored = Store::i().settings().value(key);
    const QVariant cur = stored.isUndefined() ? def : stored.toVariant();
    auto *buttons = new QList<QPushButton *>;
    for (const Opt &o : opts) {
        auto *b = new QPushButton(o.text);
        b->setObjectName("Seg");
        b->setFixedHeight(30);
        b->setCursor(Qt::PointingHandCursor);
        b->setFocusPolicy(Qt::NoFocus);
        b->setEnabled(enabled && o.enabled);
        b->setProperty("active", cur == o.value);
        buttons->append(b);
        h->addWidget(b);
        connect(b, &QPushButton::clicked, this, [key, value = o.value, b, buttons]() {
            for (QPushButton *x : *buttons) { x->setProperty("active", x == b); repolish(x); }
            Store::i().setSetting(key, QJsonValue::fromVariant(value));
        });
    }
    connect(host, &QObject::destroyed, [buttons]() { delete buttons; });
    static_cast<QHBoxLayout *>(f->layout())->addWidget(host, 0, Qt::AlignVCenter);
    m_syncs << [buttons, opts, key, def]() {
        const QJsonValue now = Store::i().settings().value(key);
        const QVariant v = now.isUndefined() ? def : now.toVariant();
        for (int i = 0; i < buttons->size() && i < opts.size(); ++i) {
            buttons->at(i)->setProperty("active", v == opts[i].value);
            repolish(buttons->at(i));
        }
    };
    return f;
}

QFrame *SettingsWindow::addSlider(QBoxLayout *into, const QString &key, int def, int lo, int hi, const QString &title,
                               const QString &desc, const QString &suffix, bool enabled)
{
    QFrame *f = row(into, title, desc, enabled);
    const int cur = qBound(lo, Store::i().num(key, def), hi);
    auto *s = new QSlider(Qt::Horizontal);
    s->setRange(lo, hi);
    s->setValue(cur);
    s->setFixedWidth(220);
    s->setCursor(Qt::PointingHandCursor);
    auto *val = makeLabel(QString::number(cur) + suffix, "RowName", Qt::AlignRight);
    val->setFixedWidth(56);
    auto *h = static_cast<QHBoxLayout *>(f->layout());
    h->addWidget(s, 0, Qt::AlignVCenter);
    h->addWidget(val, 0, Qt::AlignVCenter);
    connect(s, &QSlider::valueChanged, this, [this, key, val, suffix](int v) {
        val->setText(QString::number(v) + suffix);
        saveSoon(this, key, v);
    });
    m_syncs << [s, val, key, def, lo, hi, suffix]() {
        if (s->isSliderDown()) return;
        const int now = qBound(lo, Store::i().num(key, def), hi);
        const QSignalBlocker block(s);
        s->setValue(now);
        val->setText(QString::number(now) + suffix);
    };
    return f;
}

QWidget *SettingsWindow::scrollPage(const QString &title, const QString &desc, QVBoxLayout **body)
{
    auto *page = new QWidget;
    auto *lay = new QVBoxLayout(page);
    lay->setContentsMargins(0, 0, 0, 0);
    lay->setSpacing(0);
    lay->addWidget(makeLabel(title, "PageTitle"));
    auto *d = makeLabel(desc, "Muted");
    d->setContentsMargins(0, 2, 0, 14);
    lay->addWidget(d);
    auto *scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto *inner = new QWidget;
    *body = new QVBoxLayout(inner);
    (*body)->setContentsMargins(0, 0, 10, 20);
    (*body)->setSpacing(8);
    scroll->setWidget(inner);
    lay->addWidget(scroll, 1);
    return page;
}

SettingsWindow::SettingsWindow(QWidget *parent) : QWidget(parent)
{
    setObjectName("SettingsWin");
    setAttribute(Qt::WA_StyledBackground);
    setAttribute(Qt::WA_DeleteOnClose);
    setWindowTitle("Dock2Win Settings");
    resize(960, 680);

    auto *root = new QHBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    auto *side = new QFrame;
    side->setObjectName("Sidebar");
    side->setFixedWidth(210);
    auto *sv = new QVBoxLayout(side);
    sv->setContentsMargins(12, 16, 12, 14);
    sv->setSpacing(4);
    auto *brand = makeLabel("Dock2Win", "PageTitle");
    brand->setContentsMargins(8, 0, 0, 12);
    sv->addWidget(brand);

    m_stack = new QStackedWidget;
    const QList<QPair<QString, QWidget *>> pages = {
        {"Apps", buildApps()}, {"Bars", buildBars()}, {"Personality", buildPersonality()},
        {"Extra", buildExtra()}, {"Permission Prompt", buildPermission()}, {"Dock2Win Others", buildOthers()}};
    for (int i = 0; i < pages.size(); ++i) {
        m_stack->addWidget(pages[i].second);
        auto *b = new QPushButton(pages[i].first);
        b->setObjectName("NavBtn");
        b->setFixedHeight(38);
        b->setCursor(Qt::PointingHandCursor);
        b->setFocusPolicy(Qt::NoFocus);
        b->setProperty("active", i == 0);
        m_nav << b;
        sv->addWidget(b);
        connect(b, &QPushButton::clicked, this, [this, i]() {
            m_stack->setCurrentIndex(i);
            for (int j = 0; j < m_nav.size(); ++j) { m_nav[j]->setProperty("active", j == i); repolish(m_nav[j]); }
        });
    }
    sv->addStretch(1);
    auto *quit = new QPushButton("Quit Dock2Win");
    quit->setObjectName("NavBtn");
    quit->setFixedHeight(38);
    quit->setCursor(Qt::PointingHandCursor);
    quit->setFocusPolicy(Qt::NoFocus);
    sv->addWidget(quit);
    connect(quit, &QPushButton::clicked, this, &SettingsWindow::quitRequested);

    auto *content = new QWidget;
    auto *cv = new QVBoxLayout(content);
    cv->setContentsMargins(28, 22, 18, 0);
    cv->addWidget(m_stack);
    root->addWidget(side);
    root->addWidget(content, 1);
    connect(&Store::i(), &Store::settingsChanged, this, &SettingsWindow::sync);
}

void SettingsWindow::showPage(int i)
{
    if (i < 0 || i >= m_nav.size()) return;
    m_stack->setCurrentIndex(i);
    for (int j = 0; j < m_nav.size(); ++j) { m_nav[j]->setProperty("active", j == i); repolish(m_nav[j]); }
}

int SettingsWindow::pageCount() const { return m_nav.size(); }

QWidget *SettingsWindow::buildApps()
{
    auto *page = new QWidget;
    auto *lay = new QVBoxLayout(page);
    lay->setContentsMargins(0, 0, 0, 0);
    lay->setSpacing(0);
    auto *head = new QHBoxLayout;
    auto *titles = new QVBoxLayout;
    titles->setSpacing(2);
    titles->addWidget(makeLabel("Apps", "PageTitle"));
    auto *d = makeLabel("Shortcuts, programs and folders shown on the bar.", "Muted");
    d->setContentsMargins(0, 0, 0, 14);
    titles->addWidget(d);
    head->addLayout(titles, 1);
    auto *add = smallButton("Add", true, 96, 34);
    head->addWidget(add, 0, Qt::AlignTop);
    lay->addLayout(head);
    connect(add, &QPushButton::clicked, this, &SettingsWindow::addAppDialog);

    auto *scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto *inner = new QWidget;
    m_appsList = new QVBoxLayout(inner);
    m_appsList->setContentsMargins(0, 0, 10, 20);
    m_appsList->setSpacing(8);
    scroll->setWidget(inner);
    lay->addWidget(scroll, 1);
    connect(&Store::i(), &Store::pinnedChanged, this, &SettingsWindow::refreshApps);
    refreshApps();
    return page;
}

void SettingsWindow::refreshApps()
{
    clearLayout(m_appsList);
    const QJsonArray apps = Store::i().rawApps();
    if (apps.isEmpty()) {
        auto *l = makeLabel("No apps on the bar yet. Press Add.", "MutedMenu", Qt::AlignHCenter);
        l->setContentsMargins(0, 40, 0, 0);
        m_appsList->addWidget(l);
        l->show();
    }
    for (int i = 0; i < apps.size(); ++i) {
        const QJsonObject o = apps[i].toObject();
        const bool folder = o.value("type").toString() == "folder";
        const QString id = o.value("id").toString();
        const QString name = o.value("name").toString();
        const QString path = o.value("path").toString();

        auto *f = new QFrame;
        f->setObjectName("SettingRow");
        auto *h = new QHBoxLayout(f);
        h->setContentsMargins(14, 10, 14, 10);
        h->setSpacing(12);
        auto *icon = new QLabel;
        const QString iconPath = o.value("custom_icon").toString().isEmpty() ? o.value("icon").toString() : o.value("custom_icon").toString();
        icon->setPixmap(folder ? Icons::pixmap(Icons::Grid, 28, Theme::Muted)
                               : Store::i().fileIcon(iconPath.isEmpty() ? path : iconPath, name, 32));
        icon->setFixedSize(32, 32);
        h->addWidget(icon);
        auto *texts = new QVBoxLayout;
        texts->setSpacing(0);
        texts->addWidget(makeLabel(name, "RowName"));
        texts->addWidget(makeLabel(folder ? QString("Folder with %1 app(s)").arg(o.value("apps").toArray().size()) : path, "Muted"));
        h->addLayout(texts, 1);

        auto *up = smallButton(QString::fromUtf8("\u25B2"), false, 34, 28);
        auto *down = smallButton(QString::fromUtf8("\u25BC"), false, 34, 28);
        up->setEnabled(i > 0);
        down->setEnabled(i < apps.size() - 1);
        h->addWidget(up);
        h->addWidget(down);
        if (!folder) {
            auto *edit = smallButton("Edit", false, 64, 28);
            h->addWidget(edit);
            connect(edit, &QPushButton::clicked, this, [this, id]() { editAppDialog(id); });
        }
        auto *rm = smallButton("Remove", false, 76, 28);
        h->addWidget(rm);

        connect(up, &QPushButton::clicked, this, [i]() {
            QJsonArray a = Store::i().rawApps();
            if (i < 1 || i >= a.size()) return;
            const QJsonValue v = a.takeAt(i);
            a.insert(i - 1, v);
            Store::i().setRawApps(a);
        });
        connect(down, &QPushButton::clicked, this, [i]() {
            QJsonArray a = Store::i().rawApps();
            if (i < 0 || i >= a.size() - 1) return;
            const QJsonValue v = a.takeAt(i);
            a.insert(i + 1, v);
            Store::i().setRawApps(a);
        });
        connect(rm, &QPushButton::clicked, this, [this, i, folder, name]() {
            if (folder && QMessageBox::question(this, "Remove folder",
                    QString("Remove \u201c%1\u201d and its apps from the bar?").arg(name)) != QMessageBox::Yes)
                return;
            QJsonArray a = Store::i().rawApps();
            if (i < 0 || i >= a.size()) return;
            a.removeAt(i);
            Store::i().setRawApps(a);
        });
        m_appsList->addWidget(f);
        f->show();
    }
    m_appsList->addStretch(1);
}

void SettingsWindow::addAppDialog()
{
    QDialog dlg(this);
    dlg.setObjectName("SettingsWin");
    dlg.setAttribute(Qt::WA_StyledBackground);
    dlg.setWindowTitle("Add an app");
    dlg.resize(520, 600);
    auto *v = new QVBoxLayout(&dlg);
    v->setContentsMargins(20, 18, 20, 16);
    v->setSpacing(10);
    v->addWidget(makeLabel("Add an app", "PageTitle"));
    auto *search = new QLineEdit;
    search->setObjectName("Field");
    search->setPlaceholderText("Search installed apps");
    search->setFixedHeight(34);
    search->addAction(Icons::icon(Icons::Search, 16, Theme::Muted), QLineEdit::LeadingPosition);
    v->addWidget(search);
    auto *list = new QListWidget;
    list->setObjectName("AppPick");
    list->setIconSize(QSize(28, 28));
    v->addWidget(list, 1);
    Store &st = Store::i();
    st.reloadApps();
    auto fill = [list, search]() {
        list->clear();
        const QString q = search->text().trimmed();
        for (const Sys::AppEntry &a : Store::i().apps) {
            if (!q.isEmpty() && !a.name.contains(q, Qt::CaseInsensitive)) continue;
            auto *it = new QListWidgetItem(QIcon(Store::i().appIcon(a, 28)), a.name);
            it->setData(Qt::UserRole, a.iconPath.isEmpty() ? a.launch : a.iconPath);
            list->addItem(it);
        }
    };
    fill();
    connect(search, &QLineEdit::textChanged, &dlg, fill);
    connect(&st, &Store::appsChanged, &dlg, fill);

    auto *buttons = new QHBoxLayout;
    auto *browse = smallButton("Browse for a file...", false, 170, 34);
    auto *cancel = smallButton("Cancel", false, 90, 34);
    auto *ok = smallButton("Add", true, 90, 34);
    buttons->addWidget(browse);
    buttons->addStretch(1);
    buttons->addWidget(cancel);
    buttons->addWidget(ok);
    v->addLayout(buttons);

    auto addEntry = [&dlg](const QString &name, const QString &path) {
        QJsonObject o;
        o.insert("id", QString::fromLatin1(QCryptographicHash::hash((path + QString::number(QDateTime::currentMSecsSinceEpoch())).toUtf8(),
                                                                   QCryptographicHash::Md5).toHex()));
        o.insert("name", name);
        o.insert("path", path);
        QJsonArray a = Store::i().rawApps();
        a.append(o);
        Store::i().setRawApps(a);
        dlg.accept();
    };
    connect(cancel, &QPushButton::clicked, &dlg, &QDialog::reject);
    connect(ok, &QPushButton::clicked, &dlg, [&]() {
        if (auto *it = list->currentItem()) addEntry(it->text(), it->data(Qt::UserRole).toString());
    });
    connect(list, &QListWidget::itemDoubleClicked, &dlg, [&](QListWidgetItem *it) { addEntry(it->text(), it->data(Qt::UserRole).toString()); });
    connect(browse, &QPushButton::clicked, &dlg, [&]() {
        const QString f = QFileDialog::getOpenFileName(&dlg, "Choose a program or shortcut", QString(),
                                                       "Programs and shortcuts (*.exe *.lnk *.bat *.cmd);;All files (*)");
        if (!f.isEmpty()) addEntry(QFileInfo(f).completeBaseName(), f);
    });
    dlg.exec();
}

void SettingsWindow::editAppDialog(const QString &id)
{
    QJsonArray apps = Store::i().rawApps();
    int idx = -1;
    for (int i = 0; i < apps.size(); ++i)
        if (apps[i].toObject().value("id").toString() == id) idx = i;
    if (idx < 0) return;
    QJsonObject o = apps[idx].toObject();

    QDialog dlg(this);
    dlg.setObjectName("SettingsWin");
    dlg.setAttribute(Qt::WA_StyledBackground);
    dlg.setWindowTitle("Edit app");
    dlg.resize(500, 360);
    auto *v = new QVBoxLayout(&dlg);
    v->setContentsMargins(20, 18, 20, 16);
    v->setSpacing(8);
    v->addWidget(makeLabel("Edit app", "PageTitle"));
    auto field = [&](const QString &label, const QString &value) {
        v->addWidget(makeLabel(label, "Muted"));
        auto *e = new QLineEdit(value);
        e->setObjectName("Field");
        e->setFixedHeight(32);
        v->addWidget(e);
        return e;
    };
    auto *name = field("Name", o.value("name").toString());
    auto *args = field("Arguments", o.value("args").toString());
    auto *cwd = field("Start in folder", o.value("cwd").toString());
    v->addWidget(makeLabel("Custom icon (png / ico), empty = the app's own icon", "Muted"));
    auto *iconRow = new QHBoxLayout;
    auto *icon = new QLineEdit(o.value("custom_icon").toString());
    icon->setObjectName("Field");
    icon->setFixedHeight(32);
    auto *pick = smallButton("Browse", false, 80, 32);
    iconRow->addWidget(icon, 1);
    iconRow->addWidget(pick);
    v->addLayout(iconRow);
    connect(pick, &QPushButton::clicked, &dlg, [&]() {
        const QString f = QFileDialog::getOpenFileName(&dlg, "Choose an icon", QString(), "Images (*.png *.ico *.jpg)");
        if (!f.isEmpty()) icon->setText(f);
    });
    v->addStretch(1);
    auto *buttons = new QHBoxLayout;
    auto *cancel = smallButton("Cancel", false, 90, 34);
    auto *ok = smallButton("Save", true, 90, 34);
    buttons->addStretch(1);
    buttons->addWidget(cancel);
    buttons->addWidget(ok);
    v->addLayout(buttons);
    connect(cancel, &QPushButton::clicked, &dlg, &QDialog::reject);
    connect(ok, &QPushButton::clicked, &dlg, [&]() {
        auto set = [&o](const char *k, const QString &val) { if (val.isEmpty()) o.remove(k); else o.insert(k, val); };
        if (!name->text().trimmed().isEmpty()) o.insert("name", name->text().trimmed());
        set("args", args->text().trimmed());
        set("cwd", cwd->text().trimmed());
        set("custom_icon", icon->text().trimmed());
        apps[idx] = o;
        Store::i().setRawApps(apps);
        dlg.accept();
    });
    dlg.exec();
}

QWidget *SettingsWindow::buildBars()
{
    QVBoxLayout *b = nullptr;
    QWidget *page = scrollPage("Bars", "Split the taskbar into an apps bar and a tools bar.", &b);
    const QList<Opt> positions = {{"Bottom", "bottom"}, {"Top", "top"}, {"Left", "left"}, {"Right", "right"}};

    addSwitch(b, "dual_bars", false, "Two bars",
              "Turn the single bar into two: a floating, circular apps bar and a tools bar for everything else. "
              "Each can sit on any edge of the screen. The glow effect is off while this is on.");
    const auto dual = []() { return Store::i().flag("dual_bars", false); };
    section(b, "Apps bar");
    enableWhen(addSegments(b, "apps_bar_position", "Position", "Which screen edge the apps bar floats on.", positions, "bottom"), dual);
    enableWhen(addSwitch(b, "apps_bar_round", true, "Circular shape",
              "Round, pill-shaped bars. With no apps on it, the apps bar is just a round 3-dot button that opens your "
              "installed apps; it grows as more apps open."), dual);
    enableWhen(addSwitch(b, "apps_bar_autohide", false, "Hide when the mouse is away",
              "Slides the apps bar off the screen until the pointer reaches its edge."), dual);
    section(b, "Tools bar");
    addSegments(b, "bar_position", "Position",
                "Which screen edge the tools bar sits on (clock, notifications, tray, custom buttons).", positions, "bottom");
    enableWhen(addSwitch(b, "tools_bar_autohide", false, "Hide when the mouse is away",
              "Slides the tools bar off the screen until the pointer reaches its edge."), dual);
    QFrame *tb = row(b, "Tools bar menu", "Choose which extra buttons (file manager and so on) sit on the tools bar.");
    auto *openMenu = smallButton("Open menu", false, 120, 30);
    static_cast<QHBoxLayout *>(tb->layout())->addWidget(openMenu);
    connect(openMenu, &QPushButton::clicked, this, &SettingsWindow::toolsMenuDialog);
    b->addStretch(1);
    return page;
}

QJsonObject SettingsWindow::theme() const
{
    QJsonObject t = Store::i().settings().value("theme").toObject();
    const auto dark = presets().value("Dark");
    for (const QString &k : kThemeKeys)
        if (!t.contains(k)) t.insert(k, dark.value(k));
    return t;
}

void SettingsWindow::setThemeColor(const QString &key, const QString &hex)
{
    QJsonObject t = theme();
    t.insert(key, hex);
    Store::i().setSetting("theme_preset", "Custom");
    Store::i().setSetting("theme", t);
}

void SettingsWindow::applyPreset(const QString &name)
{
    const auto all = presets();
    if (!all.contains(name)) return;
    QJsonObject t;
    for (const QString &k : kThemeKeys) t.insert(k, all[name].value(k));
    Store::i().setSetting("theme_preset", name);
    Store::i().setSetting("theme", t);
    for (const auto &pr : std::as_const(m_colorEdits))
        if (auto *e = qobject_cast<QLineEdit *>(pr.second)) e->setText(t.value(pr.first).toString());
}

void SettingsWindow::addColorRow(QBoxLayout *into, const QString &key)
{
    const auto lbl = kThemeLabels.value(key);
    QFrame *f = row(into, lbl.first, lbl.second);
    auto *h = static_cast<QHBoxLayout *>(f->layout());
    auto *swatch = new QPushButton;
    swatch->setObjectName("Swatch");
    swatch->setFixedSize(40, 28);
    swatch->setCursor(Qt::PointingHandCursor);
    auto *edit = new QLineEdit(theme().value(key).toString());
    edit->setObjectName("Field");
    edit->setFixedSize(96, 30);
    edit->setMaxLength(7);
    auto paint = [swatch](const QString &hex) {
        swatch->setStyleSheet(QString("QPushButton#Swatch { background: %1; border: 1px solid rgba(255,255,255,60); border-radius: 6px; }").arg(hex));
    };
    paint(edit->text());
    connect(edit, &QLineEdit::textChanged, swatch, [paint](const QString &hex) { if (hex.size() == 7) paint(hex); });
    h->addWidget(swatch, 0, Qt::AlignVCenter);
    h->addWidget(edit, 0, Qt::AlignVCenter);
    m_colorEdits.append({key, edit});

    auto commit = [this, key, edit, paint]() {
        QString v = edit->text().trimmed();
        if (!v.startsWith('#')) v.prepend('#');
        static const QRegularExpression ok("^#[0-9a-fA-F]{6}$");
        if (!ok.match(v).hasMatch()) { edit->setText(theme().value(key).toString()); return; }
        v = v.toLower();
        edit->setText(v);
        paint(v);
        setThemeColor(key, v);
    };
    connect(edit, &QLineEdit::editingFinished, this, commit);
    connect(swatch, &QPushButton::clicked, this, [this, edit, commit]() {
        const QColor c = QColorDialog::getColor(QColor(edit->text()), this, "Choose a color");
        if (c.isValid()) { edit->setText(c.name()); commit(); }
    });
}

QWidget *SettingsWindow::buildPersonality()
{
    QVBoxLayout *b = nullptr;
    QWidget *page = scrollPage("Personality", "How the bar looks.", &b);

    addSlider(b, "taskbar_scale", 100, 75, 150, "Scale taskbar", "Resize the bar, its icons and its text.", "%");

    section(b, "Layout");
    addSlider(b, "corner_radius", 14, 0, 20, "Corner radius", "Roundness of the bar, tooltips, menus and buttons.", " px");
    addSegments(b, "bar_position", "Bar position", "Which screen edge the bar sits on.",
                {{"Bottom", "bottom"}, {"Top", "top"}, {"Left", "left"}, {"Right", "right"}}, "bottom");
    addSlider(b, "bar_opacity", 100, 60, 100, "Bar opacity", "Lower it to let the desktop show through.", "%");
    const auto single = []() { return !Store::i().flag("dual_bars", false); };
    enableWhen(addSegments(b, "dock_align", "Dock alignment", "Centre the app icons, or start them at the left (top on a side bar).",
                {{"Center", "center"}, {"Left", "left"}}, "center"), single);
    addSegments(b, "bar_apps", "Apps on the bar", "Show your pinned apps, the apps that are open right now, or both.",
                {{"Pinned", "pinned"}, {"Open", "open"}, {"Both", "both"}}, "pinned");
    addSegments(b, "icon_zoom", "Zoom on hover", "Icons rise out of the bar and grow under the pointer.",
                {{"Off", "off"}, {"Small", "small"}, {"Large", "large"}}, "off");

    section(b, "Clock");
    addSegments(b, "clock_24h", "Time format", "12-hour with AM/PM, or 24-hour.", {{"12-hour", false}, {"24-hour", true}}, false);
    addSwitch(b, "clock_seconds", false, "Show seconds", "Add seconds to the time.");
    addSwitch(b, "clock_date", false, "Show date", "Show the date under the time.");

    section(b, "Effects");
    enableWhen(addSegments(b, "glow_mode", "Glow / shadow", "A soft glow in the accent colour, or a drop shadow, around the bar.",
                {{"Off", "off"}, {"Glow", "glow"}, {"Shadow", "shadow"}}, "off"), single);
    enableWhen(addSlider(b, "glow_size", 14, 4, 30, "Glow size", "How far the glow or shadow spreads.", " px"),
               [single]() { return single() && Store::i().str("glow_mode", "off") != "off"; });
    addSlider(b, "animation_speed", 100, 50, 250, "Animation speed", "Menu animations: slower is smoother, faster is snappier.", "%");

    section(b, "Bar items");
    addSwitch(b, "show_wifi", true, "Wi-Fi icon", "Show the Wi-Fi status icon.");
    addSwitch(b, "show_sound", true, "Sound icon", "Show the volume icon.");
    addSwitch(b, "show_battery", true, "Battery icon", "Show the battery icon (only on PCs with a battery).");
    addSwitch(b, "show_clock", true, "Clock", "Show the time.");
    addSwitch(b, "show_extras", false, "Extras button", "Opens the Extra features panel.");
    addSwitch(b, "show_bell", false, "Notification bell", "A bell next to the clock. What it opens is chosen on the Extra page.");
    addSwitch(b, "show_arrow", true, "Overflow arrow",
              "Hiding it shows every app on the bar instead of tucking extras into a menu.");

    section(b, "Theme");
    QFrame *pr = row(b, "Preset", "Start from a ready-made look, then tweak any colour.");
    auto *combo = new QComboBox;
    combo->setObjectName("Opt");
    combo->setFixedWidth(170);
    combo->addItems(kPresetOrder);
    combo->addItem("Custom");
    const QString cur = Store::i().str("theme_preset", "Dark");
    combo->setCurrentText(kPresetOrder.contains(cur) ? cur : "Custom");
    static_cast<QHBoxLayout *>(pr->layout())->addWidget(combo, 0, Qt::AlignVCenter);
    m_presetCombo = combo;
    connect(combo, &QComboBox::textActivated, this, [this](const QString &n) { applyPreset(n); });

    QFrame *ex = row(b, "Export / import", "Save the scale, look and theme to a JSON file, or load them from one.");
    auto *eb = smallButton("Export", false, 84, 30);
    auto *ib = smallButton("Import", false, 84, 30);
    static_cast<QHBoxLayout *>(ex->layout())->addWidget(eb);
    static_cast<QHBoxLayout *>(ex->layout())->addWidget(ib);
    connect(eb, &QPushButton::clicked, this, &SettingsWindow::exportLook);
    connect(ib, &QPushButton::clicked, this, &SettingsWindow::importLook);
    auto *status = makeLabel("", "Muted");
    status->setWordWrap(true);
    b->addWidget(status);
    m_status = status;

    m_colorEdits.clear();
    for (const QString &k : kThemeKeys) addColorRow(b, k);
    b->addStretch(1);
    return page;
}

static const QStringList kLookKeys = {"taskbar_scale", "corner_radius", "bar_position", "bar_opacity", "dock_align", "bar_apps",
                                      "icon_zoom", "clock_24h", "clock_seconds", "clock_date", "glow_mode", "glow_size",
                                      "animation_speed", "show_wifi", "show_sound", "show_battery", "show_clock",
                                      "show_extras", "show_bell", "show_arrow", "theme_preset", "theme"};

void SettingsWindow::exportLook()
{
    const QString f = QFileDialog::getSaveFileName(this, "Export look", "dock2win-look.json", "JSON (*.json)");
    if (f.isEmpty()) return;
    QJsonObject out;
    for (const QString &k : kLookKeys)
        if (Store::i().settings().contains(k)) out.insert(k, Store::i().settings().value(k));
    out.insert("theme", theme());
    QFile file(f);
    const bool ok = file.open(QIODevice::WriteOnly) && file.write(QJsonDocument(out).toJson(QJsonDocument::Indented)) > 0;
    static_cast<QLabel *>(m_status)->setText(ok ? "Exported to " + f : "Couldn't write " + f);
}

void SettingsWindow::importLook()
{
    const QString f = QFileDialog::getOpenFileName(this, "Import look", QString(), "JSON (*.json)");
    if (f.isEmpty()) return;
    QFile file(f);
    if (!file.open(QIODevice::ReadOnly)) { static_cast<QLabel *>(m_status)->setText("Couldn't read " + f); return; }
    const QJsonObject in = QJsonDocument::fromJson(file.readAll()).object();
    int n = 0;
    for (const QString &k : kLookKeys) {
        if (!in.contains(k)) continue;
        Store::i().setSetting(k, in.value(k));
        ++n;
    }
    static_cast<QLabel *>(m_status)->setText(n ? QString("Imported %1 setting(s). They are applied now.").arg(n)
                                               : "That file has no look settings.");
}

QWidget *SettingsWindow::buildExtra()
{
    QVBoxLayout *b = nullptr;
    QWidget *page = scrollPage("Extra", "What the bar's buttons do.", &b);
    addSegments(b, "tray_menu", "Wi-Fi, sound and battery menu", "Open the Windows menu, or the bar's own custom one.",
                {{"Windows", "windows"}, {"Custom", "custom"}}, "windows");
    addSegments(b, "bell_menu", "Notification bell menu",
                "Open the Windows notification center, or the bar's own list in your theme. "
                "(The Windows one stays empty if \"Hide the Windows banner\" is on.)",
                {{"Windows", "windows"}, {"Custom", "custom"}}, "windows");
    addSegments(b, "apps_view", "Installed apps view",
                "The apps button opens a small menu, or a full-screen page of apps with icons.",
                {{"Menu", "menu"}, {"Full screen", "fullscreen"}}, "menu");
    section(b, "Custom buttons");
    auto *host = new QWidget;
    m_cbList = new QVBoxLayout(host);
    m_cbList->setContentsMargins(0, 0, 0, 0);
    m_cbList->setSpacing(8);
    b->addWidget(host);
    QFrame *add = row(b, "Add a button",
                      QString("Put your own button on the left or right of the bar (up to %1). "
                              "Clicking it presses a key combination or opens an app.").arg(CustomButtons::Max));
    auto *addBtn = smallButton("Add button", false, 110, 30);
    static_cast<QHBoxLayout *>(add->layout())->addWidget(addBtn);
    connect(addBtn, &QPushButton::clicked, this, [this]() {
        if (CustomButtons::load().size() >= CustomButtons::Max) {
            QMessageBox::information(this, "Custom buttons",
                                     QString("You can have up to %1 custom buttons.").arg(CustomButtons::Max));
            return;
        }
        buttonDialog(QString());
    });
    refreshCustomButtons();
    b->addStretch(1);
    return page;
}

QWidget *SettingsWindow::buildOthers()
{
    QVBoxLayout *b = nullptr;
    QWidget *page = scrollPage("Dock2Win Others", "Extra features that run alongside the bar, in your theme.", &b);
    section(b, "Notifications");
    addSwitch(b, "notifications", false, "Notifications",
              "Show Windows notifications as popups at the top center of the screen, using your bar's colors, "
              "corner radius and fonts.");
    enableWhen(addSwitch(b, "notif_hide_native", true, "Hide the Windows banner",
              "Dismiss Windows' own bottom-right banner after it appears. It also leaves the notification center. "
              "Needs notification access: Settings > Privacy & security > Notifications."),
               []() { return Store::i().flag("notifications", false); });
    addSwitch(b, "notif_show_app", true, "Show app name", "The app that sent the notification.");
    addSwitch(b, "notif_show_title", true, "Show title", "The notification's headline.");
    addSwitch(b, "notif_show_body", true, "Show description", "The notification's text.");
    addSwitch(b, "notif_save_history", true, "Remember notifications",
              "Keep the bell's list after restarts by saving it to notif_history.json in your Dock2Win folder. "
              "The file is plain text and includes the notification text.");
    addSlider(b, "notif_seconds", 5, 2, 15, "Time on screen", "How long each popup stays before it fades out.", " s");
    QFrame *t = row(b, "Test notification", "Show a sample popup to preview how it looks.");
    auto *test = smallButton("Show test", false, 110, 30);
    static_cast<QHBoxLayout *>(t->layout())->addWidget(test);
    connect(test, &QPushButton::clicked, this, []() {
        Store::i().setSetting("notif_test", double(QDateTime::currentMSecsSinceEpoch()));
    });

    section(b, "Pull-down panel");
    addSwitch(b, "pull_shade", false, "Pull-down panel",
              "Hold the left mouse button on the grab handle at the top center of the main screen and drag it down. "
              "A panel follows your cursor with the time, Wi-Fi, battery, brightness, volume and your notifications. "
              "Let go past a third of the way to keep it open; close it by dragging it up, clicking outside it or "
              "pressing Esc. Only a small spot around the handle stops passing clicks to other apps; the rest of the "
              "top edge is untouched. Brightness needs a laptop screen or a monitor with DDC/CI.");
    const auto shade = []() { return Store::i().flag("pull_shade", false); };
    enableWhen(addSwitch(b, "pull_shade_hint", true, "Show the grab handle",
              "A small bar at the top center of the screen showing where to grab to start pulling down. It grows and "
              "lights up when your cursor is over it. Only shown while the pull-down panel is on. With it off, the "
              "pull spot is still there, just invisible."), shade);
    enableWhen(addSwitch(b, "pull_shade_hide_fullscreen", false, "Hide in fullscreen apps",
              "Switch the pull-down panel off while a game, video or presentation is fullscreen, so its top-edge strip "
              "and grab handle don't get in the way. It follows the same fullscreen detection the bar uses to hide "
              "itself, and comes back as soon as you leave fullscreen."), shade);
    b->addStretch(1);
    return page;
}

static void storeButtons(const QList<CustomButton> &list)
{
    QJsonArray a;
    for (const CustomButton &b : list) a.append(CustomButtons::toJson(b));
    Store::i().setSetting("custom_buttons", a);
}

static void removeOwnIcon(const QString &path)
{
    if (!path.isEmpty() && path.startsWith(Store::i().dataDir() + "/icons/") && QFileInfo::exists(path))
        QFile::remove(path);
}

void SettingsWindow::refreshCustomButtons()
{
    if (!m_cbList) return;
    clearLayout(m_cbList);
    for (const CustomButton &b : CustomButtons::load()) {
        QString what = b.action == "keys" ? "presses " + b.value
                                          : "opens " + (b.value.size() > 40 ? b.value.left(39) + QString::fromUtf8("\u2026") : b.value);
        QFrame *f = row(m_cbList, b.title,
                        QString("%1 side  \u00b7  %2").arg(b.side == "left" ? "Left" : "Right", what));
        f->show();
        auto *h = static_cast<QHBoxLayout *>(f->layout());
        auto *edit = smallButton("Edit", false, 70, 30);
        auto *rm = smallButton("Remove", false, 84, 30);
        h->addWidget(edit);
        h->addWidget(rm);
        connect(edit, &QPushButton::clicked, this, [this, id = b.id]() { buttonDialog(id); });
        connect(rm, &QPushButton::clicked, this, [this, id = b.id]() {
            QList<CustomButton> all = CustomButtons::load(), keep;
            for (const CustomButton &x : all) {
                if (x.id == id) removeOwnIcon(x.icon);
                else keep << x;
            }
            storeButtons(keep);
            refreshCustomButtons();
        });
    }
}

void SettingsWindow::buttonDialog(const QString &id)
{
    QList<CustomButton> all = CustomButtons::load();
    CustomButton btn{QUuid::createUuid().toString(QUuid::Id128).left(8), "", "", "right", "keys", ""};
    const bool isNew = id.isEmpty();
    if (!isNew)
        for (const CustomButton &x : all) if (x.id == id) btn = x;

    static const QString keysHint = "Press Record, then press the keys (one key, Win on its own, or any combination) "
                                    "and let go. Or type it, like ctrl+alt+t.";
    QDialog dlg(this);
    dlg.setObjectName("SettingsWin");
    dlg.setAttribute(Qt::WA_StyledBackground);
    dlg.setWindowTitle(isNew ? "Add button" : "Edit button");
    dlg.resize(500, 600);
    auto *v = new QVBoxLayout(&dlg);
    v->setContentsMargins(24, 20, 24, 18);
    v->setSpacing(6);

    QString icon = btn.icon, newIcon;
    QString side = btn.side, action = btn.action;

    auto *iconRow = new QHBoxLayout;
    iconRow->setSpacing(16);
    auto *preview = new QLabel;
    preview->setFixedSize(56, 56);
    iconRow->addWidget(preview);
    auto *col = new QVBoxLayout;
    col->setSpacing(6);
    col->addWidget(makeLabel("Icon (a PNG picture)", "Muted"));
    auto *ib = new QHBoxLayout;
    auto *chooseIcon = smallButton("Choose PNG", false, 110, 30);
    auto *resetIcon = smallButton("Remove", false, 80, 30);
    ib->addWidget(chooseIcon);
    ib->addWidget(resetIcon);
    ib->addStretch(1);
    col->addLayout(ib);
    iconRow->addLayout(col, 1);
    v->addLayout(iconRow);
    v->addSpacing(10);

    v->addWidget(makeLabel("Title", "Muted"));
    auto *title = new QLineEdit(btn.title);
    title->setObjectName("Field");
    title->setPlaceholderText("Shown when you point at the button");
    title->setFixedHeight(34);
    v->addWidget(title);
    v->addSpacing(8);

    auto segRow = [&](const QString &label, const QStringList &texts, const QString &current,
                      std::function<void(int)> onPick) {
        v->addWidget(makeLabel(label, "Muted"));
        auto *h = new QHBoxLayout;
        h->setSpacing(4);
        auto *list = new QList<QPushButton *>;
        for (int i = 0; i < texts.size(); ++i) {
            auto *sb = new QPushButton(texts[i]);
            sb->setObjectName("Seg");
            sb->setFixedHeight(30);
            sb->setFocusPolicy(Qt::NoFocus);
            sb->setCursor(Qt::PointingHandCursor);
            sb->setProperty("active", texts[i] == current);
            list->append(sb);
            h->addWidget(sb);
            connect(sb, &QPushButton::clicked, &dlg, [list, sb, i, onPick]() {
                for (QPushButton *x : *list) { x->setProperty("active", x == sb); repolish(x); }
                onPick(i);
            });
        }
        h->addStretch(1);
        v->addLayout(h);
        v->addSpacing(8);
    };
    segRow("Where on the bar", {"Left", "Right"}, side == "left" ? "Left" : "Right",
           [&side](int i) { side = i == 0 ? "left" : "right"; });

    auto *valueTitle = makeLabel("", "Muted");
    auto *value = new QLineEdit(btn.value);
    value->setObjectName("Field");
    value->setFixedHeight(34);
    auto *record = smallButton("Record", false, 90, 34);
    auto *browse = smallButton("Browse", false, 90, 34);
    auto *hint = makeLabel("", "Muted");
    hint->setWordWrap(true);
    auto *error = makeLabel("", "Muted");
    error->setWordWrap(true);
    error->setStyleSheet(QString("color: %1;").arg(Theme::Danger.name()));

    auto applyAction = [&](bool keepValue) {
        const bool keys = action == "keys";
        valueTitle->setText(keys ? "Key combination" : "App, file or address");
        hint->setText(keys ? keysHint : "An .exe, a shortcut, a file, or an address such as ms-settings:display.");
        value->setPlaceholderText(keys ? "ctrl+alt+t" : "Path to an app or shortcut");
        record->setVisible(keys);
        browse->setVisible(!keys);
        if (!keepValue) value->clear();
    };
    QString previousAction = action;
    segRow("When clicked", {"Press keys", "Open app"}, action == "keys" ? "Press keys" : "Open app",
           [&](int i) {
               const QString next = i == 0 ? "keys" : "app";
               if (next == action) return;
               action = next;
               applyAction(false);
           });
    v->addWidget(valueTitle);
    auto *valueRow = new QHBoxLayout;
    valueRow->setSpacing(8);
    valueRow->addWidget(value, 1);
    valueRow->addWidget(record);
    valueRow->addWidget(browse);
    v->addLayout(valueRow);
    v->addWidget(hint);
    applyAction(true);
    v->addStretch(1);
    v->addWidget(error);

    auto refreshPreview = [&]() {
        const int px = 56;
        QPixmap pm;
        if (!icon.isEmpty() && QFileInfo::exists(icon)) {
            pm = QPixmap(icon).scaled(px * 2, px * 2, Qt::KeepAspectRatio, Qt::SmoothTransformation);
            pm.setDevicePixelRatio(2);
        }
        if (pm.isNull()) pm = Icons::discLetterIcon(title->text(), px);
        preview->setPixmap(pm);
    };
    refreshPreview();
    connect(title, &QLineEdit::textChanged, &dlg, refreshPreview);

    connect(chooseIcon, &QPushButton::clicked, &dlg, [&]() {
        const QString f = QFileDialog::getOpenFileName(&dlg, "Choose an icon", QString(),
                                                       "PNG images (*.png);;All images (*.png *.jpg *.jpeg *.ico *.bmp *.gif *.webp)");
        if (f.isEmpty()) return;
        const QString imported = CustomButtons::importIcon(f, "button_" + btn.id);
        if (imported.isEmpty()) { error->setText("Couldn't read that image."); return; }
        removeOwnIcon(newIcon);
        newIcon = imported;
        icon = imported;
        error->clear();
        refreshPreview();
    });
    connect(resetIcon, &QPushButton::clicked, &dlg, [&]() { removeOwnIcon(newIcon); newIcon.clear(); icon.clear(); refreshPreview(); });
    connect(browse, &QPushButton::clicked, &dlg, [&]() {
        const QString f = QFileDialog::getOpenFileName(&dlg, "Choose an app, shortcut or file", QDir::homePath(),
                                                       "Apps and shortcuts (*.exe *.lnk);;All files (*.*)");
        if (!f.isEmpty()) value->setText(QDir::toNativeSeparators(f));
    });

    auto *recorder = new KeyRecorder(&dlg);
    auto *timeout = new QTimer(&dlg);
    timeout->setSingleShot(true);
    auto stopRecording = [&]() {
        recorder->stop();
        timeout->stop();
        record->setText("Record");
        if (action == "keys") hint->setText(keysHint);
    };
    connect(timeout, &QTimer::timeout, &dlg, stopRecording);
    connect(recorder, &KeyRecorder::changed, &dlg, [&](const QString &t) { value->setText(t); });
    connect(recorder, &KeyRecorder::done, &dlg, [&](const QString &t) { value->setText(t); stopRecording(); });
    connect(record, &QPushButton::clicked, &dlg, [&]() {
        if (recorder->recording()) { stopRecording(); return; }
        error->clear();
        if (!recorder->start()) { error->setText("Couldn't start recording keys."); return; }
        record->setText("Press keys...");
        hint->setText("Press the keys now and let go. While recording the keyboard is held by this window, "
                      "so Win won't open Start. Click the button again to cancel.");
        timeout->start(20000);
    });

    v->addSpacing(6);
    auto *buttons = new QHBoxLayout;
    auto *cancel = smallButton("Cancel", false, 90, 34);
    auto *save = smallButton("Save", true, 90, 34);
    buttons->addStretch(1);
    buttons->addWidget(cancel);
    buttons->addWidget(save);
    v->addLayout(buttons);
    connect(cancel, &QPushButton::clicked, &dlg, [&]() { stopRecording(); removeOwnIcon(newIcon); dlg.reject(); });
    connect(save, &QPushButton::clicked, &dlg, [&]() {
        stopRecording();
        const QString t = title->text().trimmed();
        QString val = value->text().trimmed();
        if (val.startsWith('"') && val.endsWith('"') && val.size() >= 2) val = val.mid(1, val.size() - 2).trimmed();
        if (t.isEmpty()) { error->setText("Give the button a title."); return; }
        if (action == "keys") {
            val = Hotkey::normalize(val, true);
            if (val.isEmpty()) { error->setText("Not a valid key combination. Try something like ctrl+alt+t, f5 or win."); return; }
        } else if (val.isEmpty()) {
            error->setText("Choose the app or file to open.");
            return;
        } else if (!CustomButtons::isAddress(val) && !QFileInfo::exists(CustomButtons::expandVars(val))) {
            error->setText("That file doesn't exist.");
            return;
        }
        if (icon != btn.icon) removeOwnIcon(btn.icon);
        CustomButton out{btn.id, t, icon, side, action, val};
        QList<CustomButton> list = CustomButtons::load();
        bool found = false;
        for (CustomButton &x : list) if (x.id == out.id) { x = out; found = true; }
        if (!found) list << out;
        storeButtons(list);
        newIcon.clear();
        refreshCustomButtons();
        dlg.accept();
    });
    dlg.exec();
    recorder->stop();
}

void SettingsWindow::toolsMenuDialog()
{
    QDialog dlg(this);
    dlg.setObjectName("SettingsWin");
    dlg.setAttribute(Qt::WA_StyledBackground);
    dlg.setWindowTitle("Tools bar menu");
    dlg.resize(480, 420);
    auto *v = new QVBoxLayout(&dlg);
    v->setContentsMargins(24, 20, 24, 18);
    v->setSpacing(8);
    v->addWidget(makeLabel("Tools bar menu", "PageTitle"));
    v->addWidget(makeLabel("Tick a button to put it on the tools bar.", "Muted"));
    v->addSpacing(8);
    const QList<ToolButtonSpec> specs = toolButtonRegistry();
    if (specs.isEmpty()) {
        auto *empty = makeLabel("No buttons are available yet.", "MutedMenu", Qt::AlignHCenter);
        empty->setContentsMargins(0, 40, 0, 0);
        v->addWidget(empty);
    }
    QStringList chosen;
    for (const QJsonValue &x : Store::i().settings().value("tools_buttons").toArray()) chosen << x.toString();
    for (const ToolButtonSpec &spec : specs) {
        QFrame *f = row(v, spec.title.isEmpty() ? spec.key : spec.title, spec.description);
        auto *sw = new Switch(chosen.contains(spec.key));
        static_cast<QHBoxLayout *>(f->layout())->addWidget(sw);
        connect(sw, &QAbstractButton::toggled, &dlg, [key = spec.key](bool on) {
            QStringList cur;
            for (const QJsonValue &x : Store::i().settings().value("tools_buttons").toArray()) cur << x.toString();
            if (on && !cur.contains(key)) cur << key;
            if (!on) cur.removeAll(key);
            QJsonArray a;
            for (const QString &k : cur) a.append(k);
            Store::i().setSetting("tools_buttons", a);
        });
    }
    v->addStretch(1);
    auto *close = smallButton("Close", false, 90, 34);
    auto *h = new QHBoxLayout;
    h->addStretch(1);
    h->addWidget(close);
    v->addLayout(h);
    connect(close, &QPushButton::clicked, &dlg, &QDialog::accept);
    dlg.exec();
}

QWidget *SettingsWindow::buildPermission()
{
    QVBoxLayout *b = nullptr;
    QWidget *page = scrollPage("Permission Prompt",
                               "Ask before apps use your microphone, camera, location and more, in your theme.", &b);
    addSwitch(b, "perm_prompt", false, "Permission prompt",
              "Show an Allow / Deny prompt whenever an app starts using your microphone, camera, location, contacts, "
              "calendar, files, Bluetooth and similar features. The prompt appears in the middle of the screen and "
              "blocks everything else until you choose. It changes the same per-app switches as Windows Settings > "
              "Privacy & security.");
    enableWhen(addSwitch(b, "perm_kill_on_deny", false, "Deny also closes the app",
              "Closing the app releases the device right away. Without this, Deny blocks the app's next access and a "
              "running app may keep what it already has open."),
               []() { return Store::i().flag("perm_prompt", false); });
    QFrame *t = row(b, "Test prompt", "Show a sample prompt to preview how it looks.");
    auto *test = smallButton("Show test", false, 110, 30);
    static_cast<QHBoxLayout *>(t->layout())->addWidget(test);
    connect(test, &QPushButton::clicked, this, []() {
        Store::i().setSetting("perm_test", double(QDateTime::currentMSecsSinceEpoch()));
    });
    section(b, "Remembered choices");
    auto *host = new QWidget;
    m_permList = new QVBoxLayout(host);
    m_permList->setContentsMargins(0, 0, 0, 0);
    m_permList->setSpacing(8);
    b->addWidget(host);
    refreshPermChoices();
    b->addStretch(1);
    return page;
}

void SettingsWindow::refreshPermChoices()
{
    clearLayout(m_permList);
    const QMap<QString, QString> choices = Perm::loadChoices();
    if (choices.isEmpty()) {
        QFrame *f = row(m_permList, "Nothing remembered yet",
                        "Tick \"Remember my choice for this app\" on a prompt and it shows up here.");
        f->show();
        return;
    }
    QFrame *head = row(m_permList, "Forget all", QString("%1 remembered choice%2.").arg(choices.size()).arg(choices.size() == 1 ? "" : "s"));
    head->show();
    auto *forget = smallButton("Forget all", false, 110, 30);
    static_cast<QHBoxLayout *>(head->layout())->addWidget(forget);
    connect(forget, &QPushButton::clicked, this, [this]() { Perm::saveChoices({}); refreshPermChoices(); });

    QList<QPair<QString, QString>> sorted;
    for (auto it = choices.begin(); it != choices.end(); ++it)
        sorted.append({it.key().section('|', 0, 0), it.key().section('|', 1)});
    std::sort(sorted.begin(), sorted.end(), [](const auto &a, const auto &b) {
        const QString x = Perm::appName(a.second).toLower(), y = Perm::appName(b.second).toLower();
        return x == y ? a.first < b.first : x < y;
    });
    for (const auto &pr : sorted) {
        const QString decision = choices.value(pr.first + "|" + pr.second);
        QString name = Perm::appName(pr.second);
        if (name.size() > 48) name = name.left(47) + QString::fromUtf8("\u2026");
        QFrame *f = row(m_permList, name, QString("%1  \u00b7  %2").arg(Perm::styleFor(pr.first).label.left(1).toUpper() +
                                                                          Perm::styleFor(pr.first).label.mid(1),
                                                                          decision == "allow" ? "Always allow" : "Always deny"));
        f->show();
        auto *rm = smallButton("Remove", false, 84, 30);
        static_cast<QHBoxLayout *>(f->layout())->addWidget(rm);
        connect(rm, &QPushButton::clicked, this, [this, pr]() {
            QMap<QString, QString> c = Perm::loadChoices();
            c.remove(pr.first + "|" + pr.second);
            Perm::saveChoices(c);
            refreshPermChoices();
        });
    }
}
