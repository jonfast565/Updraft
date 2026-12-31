// +--------------------------------------------------------------------------------------------------+
// | File:        RolloutsDesk.h                                                                      |
// | Description: The Rollouts page: the staged rollouts, the commands sent, the scripts that run by  |
// |              themselves, and what is waiting for a second signature.                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet_ui/CommandsDesk.h"
#include "updraft/fleet_ui/Export.h"
#include "updraft/fleet_ui/ReviewDesk.h"
#include "updraft/fleet_ui/SchedulesDesk.h"
#include "updraft/fleet_ui/StagedDesk.h"

namespace updraft::fleet_ui
{

// The Rollouts page: the staged rollouts, the commands sent, the scripts that run by themselves, and what is waiting
// for a second signature.
class UPDRAFT_FLEET_UI_EXPORT RolloutsDesk : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by ConsoleDesk")
    Q_PROPERTY(updraft::fleet_ui::StagedDesk* staged READ staged CONSTANT FINAL)
    Q_PROPERTY(updraft::fleet_ui::CommandsDesk* commands READ commands CONSTANT FINAL)
    Q_PROPERTY(updraft::fleet_ui::SchedulesDesk* schedules READ schedules CONSTANT FINAL)
    Q_PROPERTY(updraft::fleet_ui::ReviewDesk* review READ review CONSTANT FINAL)
    Q_PROPERTY(int view READ view WRITE setView NOTIFY viewChanged FINAL)
public:
    enum View
    {
        Staged,
        Commands,
        Schedules,
        Waiting
    };
    Q_ENUM(View)

    explicit RolloutsDesk(ConsoleCore* core, QObject* parent = nullptr)
        : QObject(parent),
          m_staged(core),
          m_commands(core),
          m_schedules(core),
          m_review(core)
    {
        const auto onScheduleAsked = [this](const QString& id)
        {
            setView(Schedules);
            m_schedules.open(id);
        };

        connect(&m_commands, &CommandsDesk::scheduleAsked, this, onScheduleAsked);
    }

    StagedDesk* staged() { return &m_staged; }

    CommandsDesk* commands() { return &m_commands; }

    SchedulesDesk* schedules() { return &m_schedules; }

    ReviewDesk* review() { return &m_review; }

    int view() const { return m_view; }

    void setView(int view)
    {
        if (view == m_view || view < Staged || view > Waiting)
        {
            return;
        }

        m_view = view;
        tell();
        emit viewChanged();
    }

    void setShown(bool on) // the page is on screen
    {
        m_shown = on;
        tell();
    }

signals:
    void viewChanged();

private:
    void tell()
    {
        m_commands.setShown(m_shown && m_view == Commands);
        m_schedules.setShown(m_shown && m_view == Schedules);
    }

    StagedDesk m_staged;
    CommandsDesk m_commands;
    SchedulesDesk m_schedules;
    ReviewDesk m_review;
    int m_view = Staged;
    bool m_shown = false;
};

} // namespace updraft::fleet_ui
