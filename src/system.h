#pragma once
#include <QList>
#include <QString>
#include <QStringList>

namespace Sys {

struct AppEntry
{
    QString name;
    QString launch;
    QString iconPath;
    QString exe;
    bool store = false;
};

struct WifiNet { QString ssid; int signal = 0; bool secured = false, known = false, connected = false; };
struct WifiState { bool ok = false; QString connected; QList<WifiNet> nets; };
struct WifiLink { bool connected = false; QString ssid; int signal = 0; };
struct PowerPlan { QString guid, name; bool active = false; };
struct Volume { bool ok = false; int level = 0; bool muted = false; };
struct Battery { bool present = false; int percent = 0; bool charging = false; };

struct OpenWindow
{
    quint64 hwnd = 0;
    QString title, exe;
    bool minimized = false;
};

QString          parseConnectedSsid(const QString &netshInterfaces);
QList<WifiNet>   parseNetworks(const QString &netshNetworks, const QStringList &knownProfiles,
                               const QString &connectedSsid);
QStringList      parseProfiles(const QString &netshProfiles);
WifiLink         parseLink(const QString &netshInterfaces);
QList<PowerPlan> parsePowerPlans(const QString &powercfgList);
QList<AppEntry>  parseStartApps(const QByteArray &json);
QString          wifiProfileXml(const QString &ssid, const QString &password, bool secured);

WifiState        wifiScan();
WifiLink         wifiLink();
bool             wifiConnect(const QString &ssid, const QString &password, bool known, bool secured,
                             QString *error);
void             wifiDisconnect();
QList<PowerPlan> powerPlans();
void             setPowerPlan(const QString &guid);
QList<AppEntry>  installedApps();

int              wifiRadioState();
bool             setWifiRadio(bool on);
int              getBrightness();
bool             setBrightness(int percent);

Volume           volume();
void             setVolume(int level);
void             setMute(bool muted);
Battery          battery();
QList<OpenWindow> openWindows();
quint64          foregroundWindow();
void             activateWindow(quint64 hwnd);
void             minimizeWindow(quint64 hwnd);
void             closeWindow(quint64 hwnd);
bool             launch(const QString &target, const QString &args = QString(), const QString &cwd = QString());
QString          exeDescription(const QString &exePath);
void             showInExplorer(const QString &path);

}
