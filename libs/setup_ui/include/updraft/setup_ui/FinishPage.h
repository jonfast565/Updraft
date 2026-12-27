// +--------------------------------------------------------------------------------------------------+
// | File:        FinishPage.h                                                                        |
// | Description: What came of it.                                                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/setup_ui/SetupPage.h"
#include "updraft/setup_ui/SetupRun.h"
#include "updraft/setup_ui/SetupWords.h"

#include <QUrl>

#include <functional>

namespace updraft::setup_ui
{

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
