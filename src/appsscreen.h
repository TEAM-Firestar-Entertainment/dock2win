#pragma once
#include <QFrame>
#include <QList>
#include <QSize>
#include <QTimer>
#include <QWidget>
#include "system.h"

class QGridLayout;
class QHBoxLayout;
class QLabel;
class QLineEdit;
class QPushButton;
class QToolButton;

class GridTile : public QFrame
{
    Q_OBJECT
public:
    GridTile(const QString &name, const QPixmap &icon, bool starred, bool hot, QWidget *parent = nullptr);
signals:
    void clicked();
    void longPressed();
    void rightClicked();
protected:
    void mousePressEvent(QMouseEvent *e) override;
    void mouseReleaseEvent(QMouseEvent *e) override;
private:
    QTimer m_hold;
    bool m_pressed = false, m_long = false;
};

class AppsScreen : public QWidget
{
    Q_OBJECT
public:
    explicit AppsScreen(const QSize &screen, QWidget *parent = nullptr);
    void focusSearch();
signals:
    void launchRequested(const Sys::AppEntry &app);
    void pinRequested(const Sys::AppEntry &app);
    void settingsRequested();
    void closeRequested();
protected:
    void wheelEvent(QWheelEvent *e) override;
    void keyPressEvent(QKeyEvent *e) override;
    bool eventFilter(QObject *obj, QEvent *e) override;
private:
    void refilter();
    void rebuildPage();
    void go(int page);
    int pageCount() const;
    void styleTabs();

    int m_cols = 10, m_rows = 5, m_page = 0;
    bool m_starredView = false;
    QList<Sys::AppEntry> m_filtered;
    QLineEdit *m_search;
    QLabel *m_count;
    QPushButton *m_tabAll, *m_tabStar;
    QGridLayout *m_grid;
    QToolButton *m_prev, *m_next;
    QHBoxLayout *m_dots;
    QTimer m_debounce;
};
