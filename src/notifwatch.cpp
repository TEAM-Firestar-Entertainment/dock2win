#include "notifwatch.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QTimer>
#include <QUuid>
#include <QXmlStreamReader>

namespace {

struct Poller : QObject
{
    Q_OBJECT
public:
    QString src;
    qint64 last = 0;
    bool inited = false;
    QString lastSig;
    QTimer *timer = nullptr;
    QTemporaryDir tmp;
    const QString conn = "d2w_wpn_" + QUuid::createUuid().toString(QUuid::Id128);

    static QString sig(const QString &path)
    {
        const QFileInfo fi(path);
        return fi.exists() ? QString("%1:%2").arg(fi.size()).arg(fi.lastModified().toMSecsSinceEpoch()) : QString("-");
    }

public slots:
    void begin()
    {
        timer = new QTimer(this);
        timer->setInterval(250);
        connect(timer, &QTimer::timeout, this, &Poller::tick);
        timer->start();
    }

    void tick()
    {
        if (!tmp.isValid() || !QFileInfo::exists(src))
            return;
        const QString s = sig(src) + "|" + sig(src + "-wal");
        if (inited && s == lastSig)
            return;

        for (const char *suffix : {"", "-wal", "-shm"}) {
            const QString from = src + suffix, to = tmp.filePath(QString("w.db") + suffix);
            QFile::remove(to);
            if (QFileInfo::exists(from))
                QFile::copy(from, to);
        }

        bool ok = true;
        {
            QSqlDatabase db = QSqlDatabase::addDatabase("QSQLITE", conn);
            db.setDatabaseName(tmp.filePath("w.db"));
            if (!db.open()) {
                ok = false;
            } else {
                QSqlQuery q(db);
                if (!inited) {
                    if (q.exec("SELECT COALESCE(MAX(Id), 0) FROM Notification") && q.next()) {
                        last = q.value(0).toLongLong();
                        inited = true;
                    } else {
                        ok = false;
                    }
                } else {
                    q.prepare("SELECT n.Id, h.PrimaryId, n.Payload FROM Notification n "
                              "LEFT JOIN NotificationHandler h ON n.HandlerId = h.RecordId "
                              "WHERE n.Id > ? ORDER BY n.Id");
                    q.addBindValue(last);
                    if (!q.exec()) {
                        ok = false;
                    } else {
                        while (q.next()) {
                            last = qMax<qint64>(last, q.value(0).toLongLong());
                            QString title, body;
                            if (NotifWatcher::parseToast(q.value(2).toByteArray(), &title, &body))
                                emit toast(q.value(1).toString(), title, body);
                        }
                    }
                }
            }
            db.close();
        }
        QSqlDatabase::removeDatabase(conn);
        if (ok)
            lastSig = s;
    }

signals:
    void toast(const QString &aumid, const QString &title, const QString &body);
};

}

bool NotifWatcher::parseToast(const QByteArray &payloadIn, QString *title, QString *body)
{
    QByteArray payload = payloadIn.trimmed();
    if (payload.startsWith("\xEF\xBB\xBF"))
        payload.remove(0, 3);
    if (payload.isEmpty() || !payload.contains("<toast"))
        return false;

    QStringList texts;
    QXmlStreamReader xml(payload);
    while (!xml.atEnd()) {
        if (xml.readNext() == QXmlStreamReader::StartElement && xml.name() == QLatin1String("text")) {
            const QString t = xml.readElementText(QXmlStreamReader::IncludeChildElements).trimmed();
            if (!t.isEmpty()) texts << t;
        }
    }
    if (xml.hasError())
        return false;
    *title = texts.value(0);
    *body = texts.size() > 1 ? texts.mid(1).join('\n') : QString();
    return !title->isEmpty() || !body->isEmpty();
}

QString NotifWatcher::databasePath()
{
    const QByteArray over = qgetenv("D2W_WPN_DB");
    if (!over.isEmpty())
        return QString::fromLocal8Bit(over);
    return qEnvironmentVariable("LOCALAPPDATA") + "/Microsoft/Windows/Notifications/wpndatabase.db";
}

NotifWatcher::NotifWatcher(QObject *parent) : QObject(parent) {}

NotifWatcher::~NotifWatcher()
{
    stop();
}

void NotifWatcher::start()
{
    if (m_thread)
        return;
    m_thread = new QThread(this);
    auto *p = new Poller;
    p->src = databasePath();
    p->moveToThread(m_thread);
    connect(m_thread, &QThread::started, p, &Poller::begin);
    connect(m_thread, &QThread::finished, p, &QObject::deleteLater);
    connect(p, &Poller::toast, this, &NotifWatcher::toast, Qt::QueuedConnection);
    m_thread->start();
}

void NotifWatcher::stop()
{
    if (!m_thread)
        return;
    m_thread->quit();
    m_thread->wait(3000);
    delete m_thread;
    m_thread = nullptr;
}

#include "notifwatch.moc"
