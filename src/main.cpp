#include "controller.h"
#include "desktop.h"
#include "flyouts.h"
#include "notifcenter.h"
#include "pullshade.h"
#include "settingswindow.h"
#include "store.h"
#include "theme.h"
#include "winapi.h"

#include <QApplication>
#include <QJsonArray>
#include <QJsonObject>
#include <QDir>
#include <QEventLoop>
#include <QLockFile>
#include <QGuiApplication>
#include <QPainter>
#include <QScreen>
#include <QTimer>
#include "metrics.h"

int main(int argc, char **argv)
{
    QStringList args;
    for (int i = 1; i < argc; ++i) args << QString::fromLocal8Bit(argv[i]);

    if (args.value(0) == "--taskbar-watchdog" && args.size() >= 3)
        return winapi::runWatchdog(args[1].toULong(), args[2].toUInt());
    if (args.value(0) == "--notify") {
        QCoreApplication core(argc, argv);
        return Store::sendNotify(args.value(1), args.value(2), args.value(3)) ? 0 : 1;
    }

    const bool preview = args.contains("--preview") || args.contains("--shots") || args.contains("--scene");
    QString scene = "dual", shots;
    for (int i = 0; i < args.size(); ++i) {
        if (args[i] == "--scene" && i + 1 < args.size()) scene = args[i + 1];
        if (args[i] == "--shots" && i + 1 < args.size()) shots = args[i + 1];
    }

    if (preview) {
        const QString dir = QDir::temp().filePath("dock2win-preview");
        QDir(dir).removeRecursively();
        Store::setDataDir(dir);
    }

    QApplication app(argc, argv);
    QApplication::setApplicationName("Dock2Win");
    QApplication::setQuitOnLastWindowClosed(false);
    Theme::apply(app, Store::i().settings());

    if (preview) {
        setFlyoutRoom(900);
        Desktop desk;
        desk.setWindowTitle("Dock2Win - UI preview (keys 1-7 switch scenes)");
        desk.show();
        if (!shots.isEmpty()) {
            QDir().mkpath(shots);
            for (const QString &name : Desktop::sceneNames()) {
                desk.showScene(name);
                QEventLoop loop;
                QTimer::singleShot(450, &loop, &QEventLoop::quit);
                loop.exec();
                desk.refit();
                QApplication::processEvents();
                desk.grab().save(QDir(shots).filePath(name + ".png"));
            }
            {
                Store::i().setSetting("theme_preset", "Dark");
                Store::i().setSetting("custom_buttons", QJsonArray{
                    QJsonObject{{"id", "a1"}, {"title", "Screenshot"}, {"icon", ""}, {"side", "right"}, {"action", "keys"}, {"value", "win+shift+s"}},
                    QJsonObject{{"id", "a2"}, {"title", "Calculator"}, {"icon", ""}, {"side", "left"}, {"action", "app"}, {"value", "calc.exe"}}});
                SettingsWindow sw;
                sw.show();
                QEventLoop loop;
                QTimer::singleShot(400, &loop, &QEventLoop::quit);
                loop.exec();
                const char *names[] = {"apps", "bars", "personality", "extra", "permission", "others"};
                for (int i = 0; i < sw.pageCount(); ++i) {
                    sw.showPage(i);
                    QApplication::processEvents();
                    sw.grab().save(QDir(shots).filePath(QString("settings_%1.png").arg(names[i])));
                }
            }
            {
                Store::i().setSetting("pull_shade", true);
                Store::i().setSetting("pull_shade_hint", true);
                desk.showScene("single");
                PullShade ps;
                ps.configure();
                auto wait = [](int ms) { QEventLoop l; QTimer::singleShot(ms, &l, &QEventLoop::quit); l.exec(); };
                qWarning("STATE start=%d", int(ps.state()));
                ps.beginDragClosed(); ps.setProgress(0.2); ps.endDrag(false); wait(700);
                qWarning("STATE after 20%% pull=%d (0=closed)", int(ps.state()));
                ps.beginDragClosed(); ps.setProgress(0.5); ps.endDrag(false); wait(900);
                qWarning("STATE after 50%% pull=%d (3=open)", int(ps.state()));
                wait(500);
                QPixmap bg = desk.grab();
                if (QWidget *w = ps.shadeWindow()) {
                    QPainter painter(&bg);
                    const int dx = (desk.width() - QGuiApplication::primaryScreen()->geometry().width()) / 2;
                    painter.drawPixmap(QPoint(dx, 0), w->grab());
                    painter.end();
                }
                bg.save(QDir(shots).filePath("pullshade.png"));
                ps.close(); wait(700);
                qWarning("STATE after close=%d (0=closed)", int(ps.state()));
                Store::i().setSetting("pull_shade", false);
                ps.configure();
            }
            {
                desk.showScene("single");
                NotificationCenter nc;
                nc.notify("Mail", "New message from Jana", "Re: invoice for October - I attached the final version, please check the totals.");
                nc.notify("Calendar", "Standup in 10 minutes", "Daily sync, Room 2");
                nc.notify("Security", "Updates are ready", "Restart your PC to finish installing 3 updates.");
                QEventLoop loop;
                QTimer::singleShot(900, &loop, &QEventLoop::quit);
                loop.exec();
                QPixmap bg = desk.grab();
                QPainter painter(&bg);
                const int dx = (desk.width() - QGuiApplication::primaryScreen()->geometry().width()) / 2;
                for (QWidget *w : QApplication::topLevelWidgets())
                    if (w->isVisible() && w != &desk && w->width() == 340 * Metrics::k() && w->height() < 200)
                        painter.drawPixmap(w->pos() + QPoint(dx, 0), w->grab());
                painter.end();
                bg.save(QDir(shots).filePath("toasts.png"));
            }
            return 0;
        }
        desk.showScene(scene);
        return app.exec();
    }

    QLockFile lock(Store::i().dataDir() + "/taskbar-qt.lock");
    lock.setStaleLockTime(0);
    if (!lock.tryLock(100))
        return 0;

    if (args.contains("--keep-taskbar"))
        app.setProperty("keepTaskbar", true);
    for (int i = 0; i + 1 < args.size(); ++i)
        if (args[i] == "--settings-app") app.setProperty("settingsAppDir", args[i + 1]);

    Controller controller;
    QObject::connect(&app, &QCoreApplication::aboutToQuit, &controller, &Controller::quit);
    controller.start();
    return app.exec();
}
