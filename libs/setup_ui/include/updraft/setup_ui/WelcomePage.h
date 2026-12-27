// +--------------------------------------------------------------------------------------------------+
// | File:        WelcomePage.h                                                                       |
// | Description: What will be done, and what this computer lacks for it (`Requires`), before         |
// |              anything is asked.                                                                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/setup_ui/SetupPage.h"
#include "updraft/setup_ui/SetupWords.h"

#include <QStringList>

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
    void checkRequirements();

    const setup::SetupSession& m_session;
    SetupWords m_says;
    QStringList m_missing;
    QStringList m_installs;
};

} // namespace updraft::setup_ui
