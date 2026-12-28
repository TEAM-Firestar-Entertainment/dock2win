#pragma once
#include <QFont>
#include <QList>
#include <QPixmap>
#include <QRect>
#include <QString>
#include <QWidget>
#include <functional>

class ZoomLayer : public QWidget
{
public:
    struct Tile { int index; QRect rect; QPixmap pix; };
    ZoomLayer();
    void present(const QRect &area, const QList<Tile> &tiles, bool hasLabel, const QRect &label, const QString &text,
                 const QFont &font);
    int indexAt(const QPoint &global) const;
    bool containsPointer(const QPoint &global) const;
    std::function<void(int index, Qt::MouseButton button)> onClick;
protected:
    void paintEvent(QPaintEvent *e) override;
    void mouseReleaseEvent(QMouseEvent *e) override;
private:
    QList<Tile> m_tiles;
    bool m_hasLabel = false;
    QRect m_label;
    QString m_text;
    QFont m_font;
};
