#pragma once
#include <QFrame>
#include <QList>
#include "icons.h"
#include "widgets.h"

class QLabel;

inline bool barVertical(const QString &position) { return position == "left" || position == "right"; }

struct BarEntry
{
    QString name;
    QPixmap icon;
    QString state;
};
QList<BarEntry> demoEntries();

class AppItems : public QWidget
{
    Q_OBJECT
public:
    explicit AppItems(Qt::Orientation o = Qt::Horizontal, QWidget *parent = nullptr);
    void setEntries(const QList<BarEntry> &entries);
    void setStates(const QStringList &states);
    QList<DockTile *> tiles;
signals:
    void entryClicked(int index);
    void entryRightClicked(int index);
    void entryHovered(int index, bool inside);
    void sizeChanged();
};

struct TrayItems
{
    bool wifi = true, sound = true, battery = true, clock = true, arrow = true, extras = false, bell = false;
};

class ToolsStrip : public QWidget
{
    Q_OBJECT
public:
    explicit ToolsStrip(Qt::Orientation o = Qt::Horizontal, QWidget *parent = nullptr);
    void setChevron(int direction);
    bool vertical() const { return m_o == Qt::Vertical; }
    Tile *gear, *extras, *tray, *bell, *chevron;
    QLabel *time, *date;

    void setItems(const TrayItems &items);
    void setClock(const QString &time, const QString &date);
    void setTray(int wifiBars, int volumeLevel, bool muted, int battery, bool charging, bool hasBattery);
    void setBadge(int unread);
    void addCustomTile(Tile *t);
private:
    Qt::Orientation m_o;
    int m_chevDir = 0;
    int m_custom = 0;
    TrayItems m_items;
    QWidget *m_clock = nullptr;
};

class SingleBar : public QFrame
{
    Q_OBJECT
    bool m_alignLeft = false;
    Qt::Orientation m_o;
    QWidget *m_leftHost = nullptr;
public:
    explicit SingleBar(Qt::Orientation o = Qt::Horizontal, QWidget *parent = nullptr);
    Tile *grid;
    AppItems *items;
    ToolsStrip *tools;
    void addLeftTile(Tile *t);
    int edgeReserve() const;
    void relayout();
    void setAlignLeft(bool on) { m_alignLeft = on; relayout(); }
protected:
    void resizeEvent(QResizeEvent *e) override;
};

class PillFrame : public QFrame
{
public:
    using QFrame::QFrame;
protected:
    void paintEvent(QPaintEvent *e) override;
};

class Dock : public PillFrame
{
    Q_OBJECT
public:
    explicit Dock(Qt::Orientation o = Qt::Horizontal, QWidget *parent = nullptr);
    Tile *grid;
    AppItems *items;
    void addLeftTile(Tile *t);
    int leftCount() const { return m_left; }
private:
    void fitMargins();
    Qt::Orientation m_o;
    QFrame *sep;
    int m_left = 0;
};

class ToolsPill : public PillFrame
{
    Q_OBJECT
public:
    explicit ToolsPill(Qt::Orientation o = Qt::Horizontal, QWidget *parent = nullptr);
    ToolsStrip *tools;
};

Tile *makeGridTile(QWidget *parent = nullptr);
