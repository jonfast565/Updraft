// +--------------------------------------------------------------------------------------------------+
// | File:        ProgressPage.h                                                                      |
// | Description: The setup wizard's page that starts the run and shows how far it is until it has    |
// |              finished.                                                                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/setup_ui/RunProgress.h"
#include "updraft/setup_ui/SetupPage.h"
#include "updraft/setup_ui/SetupWords.h"

namespace updraft::setup_ui
{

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

} // namespace updraft::setup_ui
