#include "widgets.h"
#include "metrics.h"
#include "theme.h"

#include <QHBoxLayout>
#include <QEnterEvent>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QScrollArea>
#include <QStyle>
#include <QVBoxLayout>

void repolish(QWidget *w)
{
    w->style()->unpolish(w);
    w->style()->polish(w);
    w->update();
}

Tile::Tile(const QIcon &icon, int iconPx, const QSize &size, QWidget *parent)
    : QToolButton(parent)
{
    setObjectName("Tile");
    setIcon(icon);
    setIconSize(QSize(iconPx, iconPx));
    setFixedSize(size);
    setToolButtonStyle(Qt::ToolButtonIconOnly);
    setFocusPolicy(Qt::NoFocus);
    setCursor(Qt::PointingHandCursor);
}

void Tile::setHot(bool on)
{
    setProperty("hot", on);
    repolish(this);
}

void Tile::mouseReleaseEvent(QMouseEvent *e)
{
    if (e->button() == Qt::RightButton && rect().contains(e->position().toPoint()))
        emit rightClicked();
    QToolButton::mouseReleaseEvent(e);
}

void Tile::enterEvent(QEnterEvent *e)
{
    QToolButton::enterEvent(e);
    emit hoverChanged(true);
}

void Tile::leaveEvent(QEvent *e)
{
    QToolButton::leaveEvent(e);
    emit hoverChanged(false);
}

Switch::Switch(bool on, QWidget *parent) : QAbstractButton(parent)
{
    setCheckable(true);
    setChecked(on);
    setFixedSize(sizeHint());
    setCursor(Qt::PointingHandCursor);
    setFocusPolicy(Qt::NoFocus);
}

void Switch::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    if (!isEnabled()) p.setOpacity(0.4);
    const QRectF r = QRectF(rect()).adjusted(0, 1, 0, -1);
    p.setPen(Qt::NoPen);
    p.setBrush(isChecked() ? Theme::Accent : QColor(Theme::Text.red(), Theme::Text.green(), Theme::Text.blue(), 50));
    p.drawRoundedRect(r, r.height() / 2, r.height() / 2);
    const qreal d = r.height() - 6;
    const qreal x = isChecked() ? r.right() - d - 3 : r.left() + 3;
    p.setBrush(isChecked() ? Theme::AccentText : Theme::Text);
    p.drawEllipse(QRectF(x, r.top() + 3, d, d));
}

Indicator::Indicator(QWidget *parent) : QWidget(parent)
{
    setAttribute(Qt::WA_TransparentForMouseEvents);
}

void Indicator::setOpen(bool open)
{
    m_open = open;
    update();
}

void Indicator::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(Qt::NoPen);
    p.setBrush(m_open ? Theme::Accent : Theme::Muted);
    const qreal r = qMin(width(), height()) / 2.0;
    p.drawRoundedRect(QRectF(rect()), r, r);
}

DockTile::DockTile(const QIcon &icon, int iconPx, const QSize &size, QWidget *parent)
    : Tile(icon, iconPx, size, parent)
{
    setProperty("kind", "dock");
    m_ind = new Indicator(this);
    m_ind->hide();
}

void DockTile::setState(const QString &state)
{
    m_ind->setOpen(state == "open");
    if (state == "open")
        m_ind->setFixedSize(S(14), S(4));
    else if (state == "minimized" || state == "background")
        m_ind->setFixedSize(S(5), S(5));
    m_ind->setVisible(state == "open" || state == "minimized" || state == "background");
    placeIndicator();
}

void DockTile::placeIndicator()
{
    m_ind->move((width() - m_ind->width()) / 2, height() - 3 - m_ind->height());
}

void DockTile::resizeEvent(QResizeEvent *e)
{
    Tile::resizeEvent(e);
    placeIndicator();
}

Row::Row(const RowSpec &s, QWidget *parent) : QFrame(parent)
{
    setObjectName("Row");
    setFixedHeight(s.height);
    setMinimumWidth(190);
    setEnabled(s.enabled);
    if (s.hot)
        setProperty("hot", true);
    if (s.enabled)
        setCursor(Qt::PointingHandCursor);

    auto *h = new QHBoxLayout(this);
    h->setContentsMargins(s.icon.isNull() ? 12 : 8, 0, 10, 0);
    h->setSpacing(10);

    if (!s.icon.isNull()) {
        m_icon = new QLabel;
        m_icon->setPixmap(s.icon);
        m_icon->setFixedSize(s.iconPx, s.iconPx);
        m_icon->setAttribute(Qt::WA_TransparentForMouseEvents);
        h->addWidget(m_icon);
    }

    auto *col = new QVBoxLayout;
    col->setContentsMargins(0, 0, 0, 0);
    col->setSpacing(0);
    col->addStretch(1);
    auto *name = makeLabel(s.text, "RowName");
    name->setAttribute(Qt::WA_TransparentForMouseEvents);
    col->addWidget(name);
    if (!s.sub.isEmpty()) {
        auto *sub = makeLabel(s.sub, "RowSub");
        sub->setAttribute(Qt::WA_TransparentForMouseEvents);
        col->addWidget(sub);
    }
    col->addStretch(1);
    h->addLayout(col, 1);

    if (!s.rightIcon.isNull()) {
        auto *ri = new QLabel;
        ri->setPixmap(s.rightIcon);
        ri->setFixedSize(s.rightIcon.deviceIndependentSize().toSize());
        ri->setAttribute(Qt::WA_TransparentForMouseEvents);
        h->addWidget(ri);
    } else if (!s.right.isEmpty()) {
        auto *r = makeLabel(s.right, "RowRight", Qt::AlignRight);
        r->setProperty("kind", s.rightKind);
        r->setAttribute(Qt::WA_TransparentForMouseEvents);
        h->addWidget(r);
    }
}

void Row::mouseReleaseEvent(QMouseEvent *e)
{
    if (isEnabled() && rect().contains(e->position().toPoint())) {
        if (e->button() == Qt::LeftButton) emit clicked();
        else if (e->button() == Qt::RightButton) emit rightClicked();
    }
    QFrame::mouseReleaseEvent(e);
}

QLabel *makeLabel(const QString &text, const char *objectName, Qt::Alignment align)
{
    auto *l = new QLabel(text);
    if (objectName)
        l->setObjectName(objectName);
    l->setAlignment(align | Qt::AlignVCenter);
    return l;
}

QPushButton *smallButton(const QString &text, bool accent, int w, int h)
{
    auto *b = new QPushButton(text);
    b->setObjectName("Small");
    b->setProperty("accent", accent);
    b->setFixedSize(w, h);
    b->setCursor(Qt::PointingHandCursor);
    b->setFocusPolicy(Qt::NoFocus);
    return b;
}

void addDivider(QVBoxLayout *lay, int space)
{
    lay->addSpacing(space);
    auto *line = new QFrame;
    line->setObjectName("Divider");
    line->setFixedHeight(1);
    lay->addWidget(line);
    lay->addSpacing(space);
}

QScrollArea *scrollWrap(QWidget *inner, int maxH)
{
    auto *sa = new QScrollArea;
    sa->setWidget(inner);
    sa->setWidgetResizable(true);
    sa->setFrameShape(QFrame::NoFrame);
    sa->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    inner->ensurePolished();
    if (inner->layout())
        inner->layout()->activate();
    const QSize hint = inner->sizeHint();
    sa->setFixedHeight(qMin(hint.height() + 2, maxH));
    sa->setMinimumWidth(qMax(hint.width(), inner->minimumWidth()) + 8);
    return sa;
}

void clearLayout(QLayout *lay)
{
    while (QLayoutItem *it = lay->takeAt(0)) {
        if (QWidget *w = it->widget()) {
            w->hide();
            w->deleteLater();
        }
        if (QLayout *l = it->layout())
            clearLayout(l);
        delete it;
    }
}
