#pragma once
#include <QObject>
#include <QPointer>
#include <QTimer>
#include <QVariantAnimation>
#include <functional>

class QWidget;

class PullShade : public QObject
{
    Q_OBJECT
public:
    enum State { Closed, Dragging, Animating, Open };
    explicit PullShade(QObject *parent = nullptr);
    ~PullShade() override;

    void configure();
    void setFullscreen(bool full);
    void stop();
    void openForTest();
    QWidget *shadeWindow() const;
    std::function<void()> closeFlyouts;

    State state() const { return m_state; }
    bool beginDragClosed();
    void beginDragOpen();
    void setProgress(double p);
    void endDrag(bool fromOpen);
    void close();
    void hintHot(bool hot);
    int panelHeight() const;
    void loadStateAsync();

private:
    class Strip;
    class Hint;
    class Shade;
    class Panel;
    void enable();
    void disable();
    void applyFullscreen();
    void setSuppressed(bool flag);
    void keepStripOnTop();
    void setHint(bool wanted);
    void syncHint();
    void animateTo(double target);
    void settled(double target);
    void tick();

    State m_state = Closed;
    bool m_enabled = false, m_hideFs = false, m_fullscreen = false, m_suppressed = false;
    QPointer<Strip> m_strip;
    QPointer<Hint> m_hint;
    QPointer<Shade> m_shade;
    QVariantAnimation *m_anim = nullptr;
    QTimer m_timer, m_guard;
    int m_ticks = 0;
};
