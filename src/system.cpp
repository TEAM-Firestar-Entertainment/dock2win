#include "system.h"
#include "winapi.h"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QTemporaryFile>
#include <QUrl>
#include <QDesktopServices>

#ifdef Q_OS_WIN
#include <windows.h>
#endif

namespace Sys {

static QString afterColon(const QString &line)
{
    const int i = line.indexOf(':');
    return i < 0 ? QString() : line.mid(i + 1).trimmed();
}

QString parseConnectedSsid(const QString &text)
{
    QString ssid;
    bool connected = false;
    for (const QString &raw : text.split('\n')) {
        const QString line = raw.trimmed();
        if (line.startsWith("SSID") && line.contains(':'))
            ssid = afterColon(line);
        else if (line.startsWith("State") && !line.startsWith("Statistics"))
            connected = afterColon(line).compare("connected", Qt::CaseInsensitive) == 0;
    }
    return connected ? ssid : QString();
}

WifiLink parseLink(const QString &text)
{
    WifiLink l;
    bool connected = false;
    for (const QString &raw : text.split('\n')) {
        const QString line = raw.trimmed();
        if (line.startsWith("SSID") && line.contains(':'))
            l.ssid = afterColon(line);
        else if (line.startsWith("State") && !line.startsWith("Statistics"))
            connected = afterColon(line).compare("connected", Qt::CaseInsensitive) == 0;
        else if (line.startsWith("Signal"))
            l.signal = afterColon(line).remove('%').toInt();
    }
    l.connected = connected && !l.ssid.isEmpty();
    if (!l.connected) { l.ssid.clear(); l.signal = 0; }
    return l;
}

QStringList parseProfiles(const QString &text)
{
    QStringList out;
    static const QRegularExpression re(R"(^\s*(?:All User Profile|User Profile)\s*:\s*(.+?)\s*$)",
                                       QRegularExpression::MultilineOption | QRegularExpression::CaseInsensitiveOption);
    auto it = re.globalMatch(text);
    while (it.hasNext())
        out << it.next().captured(1);
    return out;
}

QList<WifiNet> parseNetworks(const QString &text, const QStringList &known, const QString &connected)
{
    QList<WifiNet> nets;
    static const QRegularExpression ssidRe(R"(^SSID\s+\d+\s*:\s*(.*)$)");
    WifiNet cur;
    bool have = false, haveSignal = false;
    auto flush = [&]() {
        if (have && !cur.ssid.isEmpty()) {
            cur.known = known.contains(cur.ssid, Qt::CaseSensitive);
            cur.connected = (cur.ssid == connected);
            nets << cur;
        }
    };
    for (const QString &raw : text.split('\n')) {
        const QString line = raw.trimmed();
        const auto m = ssidRe.match(line);
        if (m.hasMatch()) {
            flush();
            cur = WifiNet();
            cur.ssid = m.captured(1).trimmed();
            have = true;
            haveSignal = false;
        } else if (have && line.startsWith("Authentication")) {
            cur.secured = afterColon(line).compare("Open", Qt::CaseInsensitive) != 0;
        } else if (have && !haveSignal && line.startsWith("Signal")) {
            cur.signal = afterColon(line).remove('%').toInt();
            haveSignal = true;
        }
    }
    flush();

    QList<WifiNet> unique;
    for (const WifiNet &n : nets) {
        bool merged = false;
        for (WifiNet &u : unique)
            if (u.ssid == n.ssid) { u.signal = qMax(u.signal, n.signal); merged = true; break; }
        if (!merged) unique << n;
    }
    std::sort(unique.begin(), unique.end(), [](const WifiNet &a, const WifiNet &b) {
        if (a.connected != b.connected) return a.connected;
        return a.signal > b.signal;
    });
    return unique;
}

QList<PowerPlan> parsePowerPlans(const QString &text)
{
    QList<PowerPlan> out;
    static const QRegularExpression re(R"(GUID:\s*([0-9a-fA-F\-]{36})\s+\((.+?)\)\s*(\*)?)");
    auto it = re.globalMatch(text);
    while (it.hasNext()) {
        const auto m = it.next();
        out << PowerPlan{m.captured(1), m.captured(2), !m.captured(3).isEmpty()};
    }
    return out;
}

QList<AppEntry> parseStartApps(const QByteArray &json)
{
    QList<AppEntry> out;
    const QJsonDocument doc = QJsonDocument::fromJson(json.trimmed());
    QJsonArray arr = doc.isArray() ? doc.array() : QJsonArray{doc.object()};
    for (const QJsonValue &v : arr) {
        const QJsonObject o = v.toObject();
        const QString name = o.value("Name").toString();
        const QString id = o.value("AppID").toString();
        if (name.isEmpty() || id.isEmpty())
            continue;
        AppEntry e;
        e.name = name;
        e.store = id.contains('!');
        e.launch = "shell:AppsFolder\\" + id;
        out << e;
    }
    return out;
}

static QString xmlEscape(QString s)
{
    s.replace('&', "&amp;").replace('<', "&lt;").replace('>', "&gt;").replace('"', "&quot;").replace('\'', "&apos;");
    return s;
}

QString wifiProfileXml(const QString &ssid, const QString &password, bool secured)
{
    const QString name = xmlEscape(ssid);
    QString security;
    if (secured)
        security = QString("<authEncryption><authentication>WPA2PSK</authentication><encryption>AES</encryption>"
                           "<useOneX>false</useOneX></authEncryption><sharedKey><keyType>passphrase</keyType>"
                           "<protected>false</protected><keyMaterial>%1</keyMaterial></sharedKey>")
                       .arg(xmlEscape(password));
    else
        security = "<authEncryption><authentication>open</authentication><encryption>none</encryption>"
                   "<useOneX>false</useOneX></authEncryption>";
    return QString("<?xml version=\"1.0\"?>\n<WLANProfile xmlns=\"http://www.microsoft.com/networking/WLAN/profile/v1\">"
                   "<name>%1</name><SSIDConfig><SSID><name>%1</name></SSID></SSIDConfig>"
                   "<connectionType>ESS</connectionType><connectionMode>auto</connectionMode>"
                   "<MSM><security>%2</security></MSM></WLANProfile>").arg(name, security);
}

#ifdef Q_OS_WIN
static QString run(const QString &program, const QStringList &args, int timeoutMs = 15000, int *code = nullptr)
{
    QProcess p;
    p.setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments *a) { a->flags |= CREATE_NO_WINDOW; });
    p.start(program, args);
    if (!p.waitForFinished(timeoutMs)) {
        p.kill();
        if (code) *code = -1;
        return {};
    }
    if (code) *code = p.exitCode();
    return QString::fromLocal8Bit(p.readAllStandardOutput());
}
#endif

#ifdef Q_OS_WIN

WifiLink wifiLink() { return parseLink(run("netsh", {"wlan", "show", "interfaces"}, 6000)); }

static QString powershell(const QString &script, const QProcessEnvironment &env)
{
    QProcess p;
    p.setProcessEnvironment(env);
    p.setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments *a) { a->flags |= CREATE_NO_WINDOW; });
    p.start("powershell", {"-NoProfile", "-NonInteractive", "-Command", script});
    if (!p.waitForFinished(20000)) { p.kill(); return {}; }
    return QString::fromLocal8Bit(p.readAllStandardOutput()).trimmed();
}

static const char *kRadioScript = R"PS(
Add-Type -AssemblyName System.Runtime.WindowsRuntime
$asTask = ([System.WindowsRuntimeSystemExtensions].GetMethods() | Where-Object { $_.Name -eq 'AsTask' -and $_.GetParameters().Count -eq 1 -and $_.GetParameters()[0].ParameterType.Name -eq 'IAsyncOperation`1' })[0]
function Await($op, $type) { $t = $asTask.MakeGenericMethod($type).Invoke($null, @($op)); $t.Wait(-1) | Out-Null; $t.Result }
[Windows.Devices.Radios.Radio,Windows.System.Devices,ContentType=WindowsRuntime] | Out-Null
[Windows.Devices.Radios.RadioAccessStatus,Windows.System.Devices,ContentType=WindowsRuntime] | Out-Null
Await ([Windows.Devices.Radios.Radio]::RequestAccessAsync()) ([Windows.Devices.Radios.RadioAccessStatus]) | Out-Null
$radios = Await ([Windows.Devices.Radios.Radio]::GetRadiosAsync()) ([System.Collections.Generic.IReadOnlyList[Windows.Devices.Radios.Radio]])
$wifi = $radios | Where-Object { $_.Kind -eq 'WiFi' } | Select-Object -First 1
if (-not $wifi) { 'none'; exit }
if ($env:RADIO_MODE -eq 'set') { Await ($wifi.SetStateAsync($env:RADIO_STATE)) ([Windows.Devices.Radios.RadioAccessStatus]) | Out-Null }
$wifi.State
)PS";

static QString radioRun(const QString &mode, const QString &state = QString())
{
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert("RADIO_MODE", mode);
    env.insert("RADIO_STATE", state);
    return powershell(QString::fromLatin1(kRadioScript), env).toLower();
}

int wifiRadioState()
{
    const QString out = radioRun("get");
    return out.endsWith("on") ? 1 : out.endsWith("off") ? 0 : -1;
}

bool setWifiRadio(bool on)
{
    const QString out = radioRun("set", on ? "On" : "Off");
    return on ? out.endsWith("on") : out.endsWith("off");
}

static QString g_brightBackend;

int getBrightness()
{
    const QString out = powershell("(Get-CimInstance -Namespace root/WMI -ClassName WmiMonitorBrightness "
                                   "-ErrorAction SilentlyContinue | Select-Object -First 1).CurrentBrightness",
                                   QProcessEnvironment::systemEnvironment());
    bool ok = false;
    const int v = out.toInt(&ok);
    if (ok) { g_brightBackend = "wmi"; return qBound(0, v, 100); }
    const int d = winapi::ddcGetBrightness();
    if (d >= 0) { g_brightBackend = "ddc"; return qBound(0, d, 100); }
    g_brightBackend = "none";
    return -1;
}

bool setBrightness(int percent)
{
    const int level = qBound(1, percent, 100);
    if (g_brightBackend == "wmi") {
        QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
        env.insert("LEVEL", QString::number(level));
        powershell("Get-CimInstance -Namespace root/WMI -ClassName WmiMonitorBrightnessMethods | "
                   "Invoke-CimMethod -MethodName WmiSetBrightness "
                   "-Arguments @{Timeout=[uint32]1;Brightness=[byte]$env:LEVEL} | Out-Null", env);
        return true;
    }
    if (g_brightBackend == "ddc") return winapi::ddcSetBrightness(level);
    return false;
}

WifiState wifiScan()
{
    WifiState st;
    const QString ifaces = run("netsh", {"wlan", "show", "interfaces"}, 8000);
    if (ifaces.isEmpty())
        return st;
    st.connected = parseConnectedSsid(ifaces);
    const QStringList known = parseProfiles(run("netsh", {"wlan", "show", "profiles"}, 8000));
    st.nets = parseNetworks(run("netsh", {"wlan", "show", "networks", "mode=bssid"}, 12000), known, st.connected);
    st.ok = true;
    return st;
}

bool wifiConnect(const QString &ssid, const QString &password, bool known, bool secured, QString *error)
{
    if (!known) {
        QTemporaryFile f(QDir::temp().filePath("d2w-wifi-XXXXXX.xml"));
        f.setAutoRemove(true);
        if (!f.open()) { if (error) *error = "Couldn't create the profile."; return false; }
        f.write(wifiProfileXml(ssid, password, secured).toUtf8());
        f.flush();
        int rc = 0;
        run("netsh", {"wlan", "add", "profile", "filename=" + f.fileName()}, 8000, &rc);
        f.close();
        if (rc != 0) { if (error) *error = "Couldn't save the network."; return false; }
    }
    int rc = 0;
    run("netsh", {"wlan", "connect", "name=" + ssid, "ssid=" + ssid}, 10000, &rc);
    if (rc != 0) { if (error) *error = "Couldn't connect."; return false; }
    return true;
}

void wifiDisconnect() { run("netsh", {"wlan", "disconnect"}, 8000); }

QList<PowerPlan> powerPlans() { return parsePowerPlans(run("powercfg", {"/list"}, 8000)); }
void setPowerPlan(const QString &guid) { run("powercfg", {"/setactive", guid}, 8000); }

static QString lnkTarget(const QString &lnk)
{
    return QFileInfo(lnk).symLinkTarget();
}

QList<AppEntry> installedApps()
{
    QHash<QString, QString> lnkByName;
    const QStringList roots = {
        qEnvironmentVariable("ProgramData") + "/Microsoft/Windows/Start Menu/Programs",
        qEnvironmentVariable("APPDATA") + "/Microsoft/Windows/Start Menu/Programs",
    };
    for (const QString &root : roots) {
        QDirIterator it(root, {"*.lnk"}, QDir::Files, QDirIterator::Subdirectories);
        while (it.hasNext()) {
            const QString path = it.next();
            lnkByName.insert(QFileInfo(path).completeBaseName(), path);
        }
    }

    QList<AppEntry> apps = parseStartApps(
        run("powershell", {"-NoProfile", "-NonInteractive", "-Command",
                           "Get-StartApps | Sort-Object Name | ConvertTo-Json -Compress"}, 25000).toUtf8());

    if (apps.isEmpty()) {
        for (auto it = lnkByName.cbegin(); it != lnkByName.cend(); ++it) {
            AppEntry e;
            e.name = it.key();
            e.launch = it.value();
            apps << e;
        }
        std::sort(apps.begin(), apps.end(), [](const AppEntry &a, const AppEntry &b) {
            return a.name.compare(b.name, Qt::CaseInsensitive) < 0; });
    }
    for (AppEntry &e : apps) {
        const QString lnk = lnkByName.value(e.name);
        if (!lnk.isEmpty()) {
            e.iconPath = lnk;
            e.exe = lnkTarget(lnk).toLower();
        }
        if (e.exe.isEmpty() && e.launch.endsWith(".exe", Qt::CaseInsensitive))
            e.exe = e.launch.toLower();
    }
    apps.erase(std::remove_if(apps.begin(), apps.end(), [](const AppEntry &a) {
        return a.name.contains("uninstall", Qt::CaseInsensitive); }), apps.end());
    return apps;
}

#else

WifiState wifiScan()
{
    WifiState st;
    st.ok = true;
    st.connected = "Home-5G";
    st.nets = {{"Home-5G", 88, true, true, true}, {"Kovac_WiFi", 64, true, true, false},
               {"Cafe Guest", 52, false, false, false}, {"TP-Link_7A3C", 31, true, false, false}};
    return st;
}
static int g_demoRadio = 1, g_demoBright = 60;
int wifiRadioState() { return g_demoRadio; }
bool setWifiRadio(bool on) { g_demoRadio = on ? 1 : 0; return true; }
int getBrightness() { return g_demoBright; }
bool setBrightness(int percent) { g_demoBright = percent; return true; }
WifiLink wifiLink() { return {true, "Home-5G", 88}; }
bool wifiConnect(const QString &, const QString &, bool, bool, QString *) { return true; }
void wifiDisconnect() {}
QList<PowerPlan> powerPlans()
{
    return {{"1", "Balanced", true}, {"2", "Power saver", false}, {"3", "High performance", false}};
}
void setPowerPlan(const QString &) {}

QList<AppEntry> installedApps()
{
    static const char *names[] = {
        "7-Zip", "Alarms & Clock", "Audacity", "Blender", "Calculator", "Calendar", "Camera", "Clipchamp", "Code",
        "Command Prompt", "Contacts", "Discord", "Docker Desktop", "Edge", "Excel", "File Explorer", "Firefox",
        "Git Bash", "GIMP", "Google Drive", "HandBrake", "Inkscape", "Java", "Krita", "Maps", "Media Player",
        "Messages", "Microsoft Store", "Movies & TV", "Notepad", "Notepad++", "Notes", "OBS Studio", "OneDrive",
        "Outlook", "Paint", "Photos", "PowerShell", "Python 3.12", "Qt Creator", "Settings", "Skype",
        "Snipping Tool", "Spotify", "Steam", "Terminal", "Thunderbird", "VLC", "Voice Recorder", "Weather",
        "WinRAR", "Word", "Xbox", "Zoom"};
    QList<AppEntry> out;
    for (const char *n : names) {
        AppEntry e;
        e.name = n;
        e.launch = QString("demo:") + n;
        e.store = QString(n).size() % 3 == 0;
        out << e;
    }
    return out;
}
#endif

#ifdef Q_OS_WIN
Volume volume()
{
    const auto v = winapi::getVolume();
    return {v.ok, v.level, v.muted};
}
void setVolume(int level) { winapi::setVolume(level); }
void setMute(bool m) { winapi::setMute(m); }
Battery battery()
{
    const auto b = winapi::battery();
    return {b.present, b.percent, b.charging};
}
#else
static Volume g_vol{true, 64, false};
Volume volume() { return g_vol; }
void setVolume(int level) { g_vol.level = level; }
void setMute(bool m) { g_vol.muted = m; }
Battery battery() { return {true, 82, true}; }
#endif

#ifndef Q_OS_WIN
static QJsonObject fakeWindows()
{
    const QByteArray path = qgetenv("D2W_FAKE_WINDOWS");
    if (path.isEmpty()) return {};
    QFile f(QString::fromLocal8Bit(path));
    return f.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(f.readAll()).object() : QJsonObject();
}
#endif

QList<OpenWindow> openWindows()
{
    QList<OpenWindow> out;
#ifndef Q_OS_WIN
    if (!qgetenv("D2W_FAKE_WINDOWS").isEmpty()) {
        for (const QJsonValue &v : fakeWindows().value("windows").toArray()) {
            const QJsonObject o = v.toObject();
            out << OpenWindow{quint64(o.value("hwnd").toDouble()), o.value("title").toString(), o.value("exe").toString(),
                              o.value("minimized").toBool()};
        }
        return out;
    }
#endif
    for (const auto &w : winapi::appWindows())
        out << OpenWindow{w.hwnd, QString::fromStdWString(w.title), QString::fromStdWString(w.exe), w.minimized};
    return out;
}

quint64 foregroundWindow()
{
#ifndef Q_OS_WIN
    if (!qgetenv("D2W_FAKE_WINDOWS").isEmpty()) return quint64(fakeWindows().value("foreground").toDouble());
#endif
    return winapi::foregroundWindow();
}
void activateWindow(quint64 hwnd) { winapi::activateWindow(hwnd); }
void minimizeWindow(quint64 hwnd) { winapi::minimizeWindow(hwnd); }
void closeWindow(quint64 hwnd) { winapi::closeWindow(hwnd); }

QString exeDescription(const QString &exePath)
{
    return QString::fromStdWString(winapi::exeDescription(QDir::toNativeSeparators(exePath).toStdWString()));
}

bool launch(const QString &target, const QString &args, const QString &cwd)
{
#ifdef Q_OS_WIN
    const QString t = target.startsWith("shell:", Qt::CaseInsensitive) || target.contains("://")
                          ? target : QDir::toNativeSeparators(target);
    return winapi::shellOpen(t.toStdWString(), args.toStdWString(), cwd.toStdWString());
#else
    Q_UNUSED(args) Q_UNUSED(cwd)
    return QDesktopServices::openUrl(QUrl::fromUserInput(target));
#endif
}

void showInExplorer(const QString &path)
{
#ifdef Q_OS_WIN
    winapi::showInExplorer(QDir::toNativeSeparators(path).toStdWString());
#else
    QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(path).absolutePath()));
#endif
}

}
