#pragma once
#include <QJsonObject>
#include <QVariant>
#include <QWidget>
#include <functional>

class QBoxLayout;
class QFrame;
class QPushButton;
class QStackedWidget;
class QVBoxLayout;

class SettingsWindow : public QWidget
{
    Q_OBJECT
public:
    explicit SettingsWindow(QWidget *parent = nullptr);
    void showPage(int index);
    int pageCount() const;
signals:
    void quitRequested();

private:
    struct Opt { QString text; QVariant value; bool enabled = true; };

    QWidget *buildApps();
    QWidget *buildBars();
    QWidget *buildPersonality();
    QWidget *buildExtra();
    QWidget *buildOthers();
    QWidget *buildPermission();
    void refreshPermChoices();
    void refreshApps();
    void refreshCustomButtons();
    void buttonDialog(const QString &id);
    void toolsMenuDialog();
    void addAppDialog();
    void editAppDialog(const QString &id);
    void exportLook();
    void importLook();

    QFrame *row(QBoxLayout *into, const QString &title, const QString &desc, bool enabled = true);
    void section(QBoxLayout *into, const QString &title);
    QFrame *addSwitch(QBoxLayout *into, const QString &key, bool def, const QString &title, const QString &desc, bool enabled = true);
    QFrame *addSegments(QBoxLayout *into, const QString &key, const QString &title, const QString &desc,
                     const QList<Opt> &opts, const QVariant &def, bool enabled = true);
    QFrame *addSlider(QBoxLayout *into, const QString &key, int def, int lo, int hi, const QString &title,
                   const QString &desc, const QString &suffix, bool enabled = true);
    void enableWhen(QFrame *f, std::function<bool()> rule);
    void sync();
    QList<std::function<void()>> m_syncs;
    void addColorRow(QBoxLayout *into, const QString &key);
    QWidget *scrollPage(const QString &title, const QString &desc, QVBoxLayout **body);

    QStackedWidget *m_stack = nullptr;
    QList<QPushButton *> m_nav;
    QVBoxLayout *m_appsList = nullptr;
    QVBoxLayout *m_cbList = nullptr;
    QVBoxLayout *m_permList = nullptr;
    QWidget *m_presetHost = nullptr;
    QJsonObject theme() const;
    void setThemeColor(const QString &key, const QString &hex);
    void applyPreset(const QString &name);
    QList<QPair<QString, QWidget *>> m_colorEdits;
    QWidget *m_presetCombo = nullptr;
    QWidget *m_status = nullptr;
};
