#include "nativebanner.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QStringList>

#ifdef Q_OS_WIN
#include <windows.h>
#endif

QString NativeBanner::scriptSource()
{
    return QStringLiteral(R"PS(param([int]$RemoveNative = 1, [int]$ParentPid = 0)
$ErrorActionPreference = 'Stop'
[Console]::OutputEncoding = New-Object System.Text.UTF8Encoding $false
function Out-Line([string]$s) { [Console]::Out.WriteLine($s); [Console]::Out.Flush() }
try {
    Add-Type -AssemblyName System.Runtime.WindowsRuntime
    $null = [Windows.UI.Notifications.Management.UserNotificationListener, Windows.UI.Notifications, ContentType = WindowsRuntime]
    $null = [Windows.UI.Notifications.UserNotification, Windows.UI.Notifications, ContentType = WindowsRuntime]
    $null = [Windows.UI.Notifications.NotificationKinds, Windows.UI.Notifications, ContentType = WindowsRuntime]
    $asTaskGeneric = ([System.WindowsRuntimeSystemExtensions].GetMethods() | Where-Object {
        $_.Name -eq 'AsTask' -and $_.GetParameters().Count -eq 1 -and $_.GetParameters()[0].ParameterType.Name -eq 'IAsyncOperation`1' })[0]
    function Await($op, $type) {
        $task = $asTaskGeneric.MakeGenericMethod($type).Invoke($null, @($op))
        $task.Wait(-1) | Out-Null
        $task.Result
    }
    $listener = [Windows.UI.Notifications.Management.UserNotificationListener]::Current
    $access = Await ($listener.RequestAccessAsync()) ([Windows.UI.Notifications.Management.UserNotificationListenerAccessStatus])
    Out-Line ("ACCESS|" + $access)
    if ($access.ToString() -ne 'Allowed') { exit 3 }

    $listType = [System.Collections.Generic.IReadOnlyList[Windows.UI.Notifications.UserNotification]]
    $seen = New-Object 'System.Collections.Generic.HashSet[uint32]'
    $pending = New-Object System.Collections.ArrayList
    $first = $true
    $tick = 0
    while ($true) {
        try {
            $items = Await ($listener.GetNotificationsAsync([Windows.UI.Notifications.NotificationKinds]::Toast)) $listType
            foreach ($n in $items) {
                $id = [uint32]$n.Id
                if ($seen.Add($id) -and -not $first) {
                    try { $info = $n.AppInfo; Out-Line ("NAME|" + $info.AppUserModelId + "|" + $info.DisplayInfo.DisplayName) } catch {}
                    [void]$pending.Add(@($id, [DateTime]::UtcNow))
                }
            }
            $first = $false
            if ($RemoveNative -eq 1) {
                $now = [DateTime]::UtcNow
                for ($i = $pending.Count - 1; $i -ge 0; $i--) {
                    if (($now - $pending[$i][1]).TotalSeconds -ge 0.5) {
                        try { $listener.RemoveNotification($pending[$i][0]) } catch { Out-Line ("ERR|remove: " + $_.Exception.Message) }
                        $pending.RemoveAt($i)
                    }
                }
            } else { $pending.Clear() }
        } catch { Out-Line ("ERR|" + $_.Exception.Message) }
        $tick++
        if ($ParentPid -gt 0 -and ($tick % 15) -eq 0 -and -not (Get-Process -Id $ParentPid -ErrorAction SilentlyContinue)) { exit 0 }
        Start-Sleep -Milliseconds 150
    }
} catch { Out-Line ("FATAL|" + $_.Exception.Message); exit 2 }
)PS");
}

bool NativeBanner::parseNameLine(const QString &line, QString *aumid, QString *display)
{
    const QStringList parts = line.trimmed().split('|');
    if (parts.size() < 3 || parts[0] != "NAME" || parts[1].isEmpty())
        return false;
    *aumid = parts[1];
    *display = parts.mid(2).join('|').trimmed();
    return !display->isEmpty();
}

NativeBanner::NativeBanner(QObject *parent) : QObject(parent) {}

NativeBanner::~NativeBanner()
{
    stop();
}

void NativeBanner::start(bool removeNative, const QString &scriptPath)
{
    stop();
    m_remove = removeNative;

    QString program;
    QStringList args;
    const QByteArray over = qgetenv("D2W_LISTENER_CMD");
    if (!over.isEmpty()) {
        args = QString::fromLocal8Bit(over).split(' ', Qt::SkipEmptyParts);
        program = args.takeFirst();
    } else {
#ifdef Q_OS_WIN
        QFile f(scriptPath);
        if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) { emit problem("Couldn't write the notification helper."); return; }
        f.write("\xEF\xBB\xBF");
        f.write(scriptSource().toUtf8());
        f.close();
        program = "powershell.exe";
        args = {"-NoProfile", "-NonInteractive", "-ExecutionPolicy", "Bypass", "-File", QDir::toNativeSeparators(scriptPath),
                "-RemoveNative", removeNative ? "1" : "0", "-ParentPid", QString::number(QCoreApplication::applicationPid())};
#else
        Q_UNUSED(scriptPath)
        return;
#endif
    }

    m_proc = new QProcess(this);
    m_proc->setProcessChannelMode(QProcess::MergedChannels);
#ifdef Q_OS_WIN
    m_proc->setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments *a) { a->flags |= CREATE_NO_WINDOW; });
#endif
    connect(m_proc, &QProcess::readyReadStandardOutput, this, &NativeBanner::onOutput);
    m_proc->start(program, args);
}

void NativeBanner::stop()
{
    if (!m_proc)
        return;
    m_proc->disconnect(this);
    m_proc->kill();
    m_proc->waitForFinished(1500);
    delete m_proc;
    m_proc = nullptr;
    m_buf.clear();
}

void NativeBanner::onOutput()
{
    m_buf += m_proc->readAllStandardOutput();
    int nl;
    while ((nl = m_buf.indexOf('\n')) >= 0) {
        const QString line = QString::fromUtf8(m_buf.left(nl)).trimmed();
        m_buf.remove(0, nl + 1);
        QString aumid, display;
        if (parseNameLine(line, &aumid, &display))
            emit name(aumid, display);
        else if (line.startsWith("ACCESS|") && line.mid(7) != "Allowed")
            emit accessDenied(line.mid(7));
        else if (line.startsWith("FATAL|") || line.startsWith("ERR|"))
            emit problem(line.section('|', 1));
    }
}
