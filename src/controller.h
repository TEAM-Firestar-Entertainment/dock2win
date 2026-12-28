#pragma once
#include <QElapsedTimer>
#include <QObject>
#include <QPixmap>
#include <QPointer>
#include <QTimer>
#include <QVariantAnimation>
#include <functional>
#include "bars.h"
#include "store.h"

class Revealer : public QObject
{
    Q_OBJECT
public:
    Revealer(std::function<void()> apply, QObject *parent);
    void go(bool show);
    double value = 1.0, goal = 1.0;
    qint64 seen = 0;
private:
    QVariantAnimation *m_anim;
    std::function<void()> m_apply;
};

class GlowWindow;
class ZoomLayer;
class AppsScreen;
class NotificationCenter;
class PermissionPrompt;
class PullShade;
class SettingsWindow;
class Flyout;
class Popup;
class Tip;

class Controller : public QObject
{
    Q_OBJECT
public:
    explicit Controller(QObject *parent = nullptr);
    ~Controller() override;
    void start();
    void quit();

private:
    struct Entry
    {
        QString key, name, exe, runPath;
        QPixmap icon, zoomIcon;
        QString state;
        QList<quint64> hwnds;
        bool pinned = false;
        Pinned pin;
    };

    void applySettings();
    QString lookSignature() const;
    void buildBars();
    void teardownBars();
    void placeBars();
    void applyReveal();
    void autohideTick();
    void updateGlow();
    void zoomTick();
    void zoomEnd();
    double zoomFactor() const;
    QPoint cursorPos() const;
    QRect hotZone(const QRect &rest, const QString &pos, bool revealed) const;
    QString positionOf(const QWidget *anchor) const;
    void registerAppBar();
    QWidget *mainBar() const;
    TrayItems trayItems() const;
    int maxVisibleApps() const;

    void refreshEntries();
    void updateClock();
    void updateTray();
    void pollWifi();
    void pollFullscreen();
    void updateHider();

    void entryClicked(int visibleIndex);
    void entryContext(int visibleIndex);
    void launchPinned(const Pinned &p);
    void openSettingsApp();
    void launchApp(const Sys::AppEntry &app);
    void pinApp(const Sys::AppEntry &app);
    void showAppsScreen();
    void toggleApps(QWidget *anchor, bool preferGrid);
    void togglePopup(const QString &key, QWidget *anchor, Qt::Alignment align, std::function<Flyout *()> make);
    void wireTile(Tile *t, std::function<QString()> tipText);
    void showTip(QWidget *anchor, const QString &text);
    void hideTip();
    QRect globalRect(const QWidget *w) const;

    QWidget *m_hostSingle = nullptr, *m_hostDock = nullptr, *m_hostPill = nullptr;
    void fitHosts();
    SingleBar *m_single = nullptr;
    Dock *m_dock = nullptr;
    ToolsPill *m_pill = nullptr;
    AppItems *items() const;
    ToolsStrip *tools() const;
    Tile *gridTile() const;

    QList<Entry> m_entries;
    int m_visible = 0;
    QString m_sig;
    QString m_front;
    QStringList m_runOrder;

    QPointer<Popup> m_popup;
    QString m_popupKey, m_lastClosedKey;
    QElapsedTimer m_sinceClose;
    QPointer<QWidget> m_screen;
    NotificationCenter *m_notif = nullptr;
    PermissionPrompt *m_perm = nullptr;
    PullShade *m_shade = nullptr;
    QPointer<SettingsWindow> m_settingsWin;

    QPointer<QWidget> m_tip;
    QTimer m_tipTimer;
    QString m_tipText;
    QPointer<QWidget> m_tipAnchor;

    QTimer m_scan, m_clock, m_tray, m_wifiTimer, m_fullscreen, m_files;
    int m_wifiBars = 0;
    QString m_wifiName;
    bool m_hidden = false, m_hiderOn = false, m_appBarSet = false;
    QString m_lookSig;
    Revealer *m_revDock = nullptr, *m_revPill = nullptr;
    GlowWindow *m_glow = nullptr;
    QString m_glowKey;
    ZoomLayer *m_zoom = nullptr;
    QTimer m_zoomTimer;
    QHash<int, double> m_zoomCur;
    QRect m_restDock, m_restPill;
    QTimer m_autohide;
    bool m_popupInDock = false, m_popupInPill = false;
    qint64 m_lastEntriesBuild = 0;
};
