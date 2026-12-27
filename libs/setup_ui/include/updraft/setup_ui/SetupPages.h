#pragma once
#include "updraft/setup_ui/RunProgress.h"
#include "updraft/setup_ui/SetupPage.h"
#include "updraft/setup_ui/SetupWords.h"

#include <QQmlListProperty>
#include <QStringList>
#include <QUrl>

#include <functional>

namespace updraft::setup_ui
{

// What will be done, and what this computer lacks for it (`Requires`), before anything is asked.
class UPDRAFT_SETUP_UI_EXPORT WelcomePage : public SetupPage
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by SetupWizard")
    Q_PROPERTY(QString advice READ advice CONSTANT FINAL)
    Q_PROPERTY(QStringList missing READ missing NOTIFY changed FINAL)
    Q_PROPERTY(QString installs READ installs NOTIFY changed FINAL)
public:
    WelcomePage(const setup::SetupSession& session, const SetupWords& says, QObject* parent)
        : SetupPage(Welcome, parent),
          m_session(session),
          m_says(says)
    {}

    QString title() const override { return m_says.headline(); }

    QString words() const override { return m_says.intro(); }

    QString why() const override;

    QString advice() const { return m_says.advice(); }

    QStringList missing() const { return m_missing; }

    QString installs() const; // what is installed with it
    void enter() override;

private:
    const setup::SetupSession& m_session;
    SetupWords m_says;
    QStringList m_missing, m_installs;
};

class UPDRAFT_SETUP_UI_EXPORT LicensePage : public SetupPage
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by SetupWizard")
    Q_PROPERTY(QString text READ text CONSTANT FINAL)
    Q_PROPERTY(bool accepted READ accepted WRITE accept NOTIFY changed FINAL)
public:
    LicensePage(const setup::SetupSession& session, const SetupWords& says, QObject* parent)
        : SetupPage(License, parent),
          m_product(says.product()),
          m_text(SetupWords::q(session.licenseText()))
    {}

    QString title() const override { return QObject::tr("License agreement"); }

    QString words() const override
    {
        return QObject::tr("Please review the license terms before installing %1.").arg(m_product);
    }

    QString why() const override { return m_accepted ? QString() : QObject::tr("Accept the license to go on."); }

    QString text() const { return m_text; }

    bool accepted() const { return m_accepted; }

    void accept(bool on);

private:
    QString m_product, m_text;
    bool m_accepted = false;
};

class UPDRAFT_SETUP_UI_EXPORT FolderPage : public SetupPage
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by SetupWizard")
    Q_PROPERTY(QString path READ path WRITE setPath NOTIFY changed FINAL)
    Q_PROPERTY(QString space READ space NOTIFY changed FINAL)
    Q_PROPERTY(QString problem READ why NOTIFY changed FINAL)
public:
    using Pick = std::function<QString(const QString& from)>;
    FolderPage(setup::SetupSession& session, const SetupWords& says, const Pick& pick, QObject* parent);

    QString title() const override { return QObject::tr("Installation folder"); }

    QString words() const override { return QObject::tr("Choose the folder to install %1 in.").arg(m_product); }

    QString why() const override { return m_problem; }

    QString path() const { return m_path; }

    QString space() const { return m_space; }

    void setPath(const QString& path);
    void enter() override;
    bool leave() override;
    void look() override;
    Q_INVOKABLE void browse();

private:
    setup::SetupSession& m_session;
    const Pick& m_pick;
    QString m_product, m_path, m_space, m_problem;
    bool m_chosen = false; // typed or picked, so no longer the script's
};

// One component to tick.
class UPDRAFT_SETUP_UI_EXPORT SectionChoice : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by SectionsPage")
    Q_PROPERTY(QString key MEMBER key CONSTANT FINAL)
    Q_PROPERTY(QString name MEMBER name CONSTANT FINAL)
    Q_PROPERTY(QString note MEMBER note CONSTANT FINAL)
    Q_PROPERTY(bool fixed MEMBER fixed CONSTANT FINAL) // always installed
    Q_PROPERTY(bool on READ on WRITE set NOTIFY changed FINAL)
public:
    SectionChoice(const QString& key_, const QString& name_, const QString& note_, bool fixed_, bool on,
                  QObject* parent)
        : QObject(parent),
          key(key_),
          name(name_),
          note(note_),
          fixed(fixed_),
          m_on(on)
    {}

    bool on() const { return m_on; }

    void set(bool on);
    const QString key, name, note;
    const bool fixed;

signals:
    void changed();

private:
    bool m_on;
};

class UPDRAFT_SETUP_UI_EXPORT SectionsPage : public SetupPage
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by SetupWizard")
    Q_PROPERTY(QQmlListProperty<updraft::setup_ui::SectionChoice> choices READ list CONSTANT FINAL)
public:
    SectionsPage(setup::SetupSession& session, const SetupWords& says, QObject* parent);

    QString title() const override { return QObject::tr("Choose components"); }

    QString words() const override { return m_says.sections(); }

    bool leave() override;
    SectionChoice* choice(const QString& key) const;

    QQmlListProperty<SectionChoice> list() { return { this, &m_choices }; }

private:
    setup::SetupSession& m_session;
    SetupWords m_says;
    QList<SectionChoice*> m_choices;
};

class UPDRAFT_SETUP_UI_EXPORT ProgressPage : public SetupPage
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by SetupWizard")
    Q_PROPERTY(updraft::setup_ui::RunProgress* progress READ progress CONSTANT FINAL)
public:
    ProgressPage(SetupRun* run, const SetupWords& says, QObject* parent)
        : SetupPage(Progress, parent),
          m_says(says),
          m_run(run),
          m_progress(run, says.product())
    {}

    QString title() const override { return m_says.running(); }

    QString words() const override { return m_says.wait(); }

    bool busy() const override { return true; }

    bool leave() override { return m_run->finished(); }

    void enter() override { m_run->start(); }

    RunProgress* progress() { return &m_progress; }

private:
    SetupWords m_says;
    SetupRun* m_run;
    RunProgress m_progress;
};

// What came of it.
class UPDRAFT_SETUP_UI_EXPORT FinishPage : public SetupPage
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by SetupWizard")
    Q_PROPERTY(bool ok READ ok NOTIFY changed FINAL)
    Q_PROPERTY(QString text READ text NOTIFY changed FINAL)
    Q_PROPERTY(bool offersDefaultApps READ offersDefaultApps NOTIFY changed FINAL)
public:
    using Open = std::function<void(const QUrl&)>;

    FinishPage(const SetupRun* run, const SetupWords& says, const Open& open, QObject* parent)
        : SetupPage(Finish, parent),
          m_run(run),
          m_says(says),
          m_open(open)
    {}

    QString title() const override { return m_says.outcome(ok()); }

    void enter() override { emit changed(); }

    bool ok() const { return m_run->result().ok; }

    QString text() const;

    bool offersDefaultApps() const { return ok() && defaultApps().isValid(); }

    Q_INVOKABLE void chooseDefaultApp() const;

private:
    QString happened() const;
    QUrl defaultApps() const; // Windows lets only the person choose: its settings
    const SetupRun* m_run;
    SetupWords m_says;
    const Open& m_open;
};

} // namespace updraft::setup_ui
