#pragma once
#include <QList>
#include <QWidget>

class Desktop : public QWidget
{
    Q_OBJECT
public:
    explicit Desktop(QWidget *parent = nullptr);

    static QStringList sceneNames();
    void showScene(const QString &name);
    void refit();

protected:
    void paintEvent(QPaintEvent *e) override;
    void keyPressEvent(QKeyEvent *e) override;

private:
    template <class T> T *add(T *w);
    void clearScene();
    void placeAbove(QWidget *w, QWidget *anchor, Qt::Alignment align, int gap = 10);
    void placeBelow(QWidget *w, QWidget *anchor, Qt::Alignment align, int gap = 10);

    struct Placement { QWidget *w, *anchor; Qt::Alignment align; int gap; };
    QList<Placement> m_placements;
    QList<QWidget *> m_scene;
};
