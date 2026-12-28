#pragma once
#include <QFrame>
#include <QFutureWatcher>
#include <QtConcurrent>
#include <QIcon>
#include <QPixmap>
#include <QAbstractButton>
#include <QToolButton>

class QLabel;
class QPushButton;
class QScrollArea;
class QVBoxLayout;

void repolish(QWidget *w);

class Tile : public QToolButton
{
    Q_OBJECT
public:
    Tile(const QIcon &icon, int iconPx, const QSize &size, QWidget *parent = nullptr);
    void setHot(bool on);
signals:
    void rightClicked();
    void hoverChanged(bool inside);
protected:
    void mouseReleaseEvent(QMouseEvent *e) override;
    void enterEvent(QEnterEvent *e) override;
    void leaveEvent(QEvent *e) override;
};

class Indicator : public QWidget
{
public:
    explicit Indicator(QWidget *parent = nullptr);
    void setOpen(bool open);
protected:
    void paintEvent(QPaintEvent *e) override;
private:
    bool m_open = false;
};

class DockTile : public Tile
{
    Q_OBJECT
public:
    DockTile(const QIcon &icon, int iconPx, const QSize &size, QWidget *parent = nullptr);
    void setState(const QString &state);
protected:
    void resizeEvent(QResizeEvent *e) override;
private:
    void placeIndicator();
    Indicator *m_ind;
};

struct RowSpec
{
    QString text, sub, right;
    QPixmap icon, rightIcon;
    int iconPx = 0;
    int height = 36;
    QString rightKind = "muted";
    bool enabled = true;
    bool hot = false;
};

class Row : public QFrame
{
    Q_OBJECT
public:
    explicit Row(const RowSpec &spec, QWidget *parent = nullptr);
    QLabel *iconLabel() const { return m_icon; }
signals:
    void clicked();
    void rightClicked();
protected:
    void mouseReleaseEvent(QMouseEvent *e) override;
private:
    QLabel *m_icon = nullptr;
};

template <class F, class D>
void runAsync(QObject *ctx, F fn, D done)
{
    using R = decltype(fn());
    auto *w = new QFutureWatcher<R>(ctx);
    QObject::connect(w, &QFutureWatcher<R>::finished, ctx, [w, done]() {
        R r = w->result();
        w->deleteLater();
        done(std::move(r));
    });
    w->setFuture(QtConcurrent::run(fn));
}

class Switch : public QAbstractButton
{
    Q_OBJECT
public:
    explicit Switch(bool on = false, QWidget *parent = nullptr);
    QSize sizeHint() const override { return QSize(44, 24); }
protected:
    void paintEvent(QPaintEvent *e) override;
};

QLabel      *makeLabel(const QString &text, const char *objectName = nullptr,
                       Qt::Alignment align = Qt::AlignLeft);
QPushButton *smallButton(const QString &text, bool accent = false, int w = 76, int h = 26);
void         addDivider(QVBoxLayout *lay, int space = 10);
QScrollArea *scrollWrap(QWidget *inner, int maxH);
void         clearLayout(QLayout *lay);
