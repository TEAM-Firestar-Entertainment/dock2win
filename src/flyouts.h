#pragma once
#include <QFrame>
#include <QLabel>
#include <QPointer>
#include <QTimer>
#include "bars.h"
#include "system.h"

void setFlyoutRoom(int px);

class QLineEdit;
class QPushButton;
class QScrollArea;
class QSlider;
class QVBoxLayout;

class Flyout : public QFrame
{
    Q_OBJECT
public:
    explicit Flyout(QWidget *parent = nullptr);
signals:
    void sizeChanged();
    void closeRequested();
protected:
    QVBoxLayout *m_body;
};

class Popup : public QWidget
{
    Q_OBJECT
public:
    static constexpr int Margin = 30;
    explicit Popup(Flyout *content);
    void openAt(const QRect &anchorGlobal, Qt::Alignment align, int gap = 12, Qt::Orientation barOrientation = Qt::Horizontal);
signals:
    void closed();
protected:
    void hideEvent(QHideEvent *e) override;
private:
    void place();
    Flyout *m_content;
    QRect m_anchor;
    Qt::Alignment m_align = Qt::AlignHCenter;
    int m_gap = 12;
    Qt::Orientation m_orient = Qt::Horizontal;
};

class TrayFlyout : public Flyout
{
    Q_OBJECT
public:
    explicit TrayFlyout(QWidget *parent = nullptr);
protected:
    void showEvent(QShowEvent *e) override;
    void hideEvent(QHideEvent *e) override;
private:
    void scan();
    void showNetworks();
    void showPlans();
    void connectTo(const Sys::WifiNet &net, const QString &password);
    void refreshLive();
    void fit();

    QScrollArea *m_scroll;
    QWidget *m_inner;
    QSlider *m_slider;
    Tile *m_mute;
    QLabel *m_pct, *m_status, *m_batt, *m_planLabel, *m_pwLabel;
    QPushButton *m_disc;
    QVBoxLayout *m_wifiList, *m_planList;
    QFrame *m_pw;
    QLineEdit *m_pwEdit;
    Sys::WifiState m_wifi;
    QList<Sys::PowerPlan> m_plans;
    Sys::WifiNet m_pwNet;
    QString m_notice;
    QTimer m_live;
    int m_vol = 0;
    bool m_muted = false;
};

class AppsFlyout : public Flyout
{
    Q_OBJECT
public:
    explicit AppsFlyout(QWidget *parent = nullptr);
signals:
    void launchRequested(const Sys::AppEntry &app);
    void pinRequested(const Sys::AppEntry &app);
    void openGrid();
protected:
    void showEvent(QShowEvent *e) override;
private:
    void apply();
    void renderChunk(int gen, int start);
    QLineEdit *m_search;
    QLabel *m_count;
    QVBoxLayout *m_list;
    QScrollArea *m_scroll;
    QList<Sys::AppEntry> m_filtered;
    QList<QPair<Sys::AppEntry, QPointer<QLabel>>> m_iconRows;
    QTimer m_debounce;
    int m_gen = 0;
};

class NotificationFlyout : public Flyout
{
    Q_OBJECT
public:
    explicit NotificationFlyout(QWidget *parent = nullptr);
protected:
    void showEvent(QShowEvent *e) override;
private:
    void render();
    QVBoxLayout *m_list;
    QScrollArea *m_scroll;
    QPushButton *m_clear;
};

class ContextFlyout : public Flyout
{
    Q_OBJECT
public:
    ContextFlyout(const QString &appName, bool pinned, int windows, bool hasLocation,
                  QWidget *parent = nullptr);
signals:
    void pinToggled();
    void closeAll();
    void openLocation();
};

class SettingsFlyout : public Flyout
{
    Q_OBJECT
public:
    explicit SettingsFlyout(QWidget *parent = nullptr);
signals:
    void quitRequested();
    void openSettings();
};

class ExtrasFlyout : public Flyout
{
    Q_OBJECT
public:
    explicit ExtrasFlyout(QWidget *parent = nullptr);
};

class OverflowFlyout : public Flyout
{
    Q_OBJECT
public:
    explicit OverflowFlyout(const QList<BarEntry> &entries, QWidget *parent = nullptr);
signals:
    void entryClicked(int index);
};

class Tip : public QLabel
{
    Q_OBJECT
public:
    explicit Tip(const QString &text, QWidget *parent = nullptr, bool shadow = true);
};
