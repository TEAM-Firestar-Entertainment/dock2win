#pragma once
#include <QObject>
#include <QProcess>
#include <QString>

class NativeBanner : public QObject
{
    Q_OBJECT
public:
    explicit NativeBanner(QObject *parent = nullptr);
    ~NativeBanner() override;
    void start(bool removeNative, const QString &scriptPath);
    void stop();
    bool running() const { return m_proc && m_proc->state() != QProcess::NotRunning; }
    bool removing() const { return m_remove; }
    static QString scriptSource();
    static bool parseNameLine(const QString &line, QString *aumid, QString *display);

signals:
    void name(const QString &aumid, const QString &display);
    void accessDenied(const QString &status);
    void problem(const QString &text);

private:
    void onOutput();
    QProcess *m_proc = nullptr;
    QByteArray m_buf;
    bool m_remove = false;
};
