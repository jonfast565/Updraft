// +--------------------------------------------------------------------------------------------------+
// | File:        ResultsDesk.h                                                                       |
// | Description: Opens the one Results window for any push, and says once when a push of several     |
// |              machines is complete.                                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/console_core/Export.h"
#include "updraft/console_core/ResultsWatcher.h"
#include "updraft/console_core/ScriptNames.h"
#include "updraft/rollout/Plan.h"
#include "updraft/ui_style/Notification.h"

#include <QHash>
#include <QSet>

namespace updraft::fleet_ui
{

// Opens the one Results window for any push, and says once when a push of several machines is complete.
class UPDRAFT_CONSOLE_CORE_EXPORT ResultsDesk : public QObject
{
    Q_OBJECT
public:
    using PlanOf = std::function<std::optional<rollout::Plan>(const QString& id)>;

    explicit ResultsDesk(QtFleetClient* client, QObject* parent = nullptr);

    void setPlans(PlanOf plans) { m_plans = std::move(plans); }

    // What a window shows: these commands on these machines, or the rollout `plan` gives.
    struct Wanted
    {
        QStringList commands;
        QStringList machines;
        ResultsWatcher::Plan plan;
        QString called = {};
    }; // called: "Script: cleanup.sh", for one this computer named

    void setShow(std::function<void(const Wanted&)> show) { m_show = std::move(show); }

    // Of these commands, for these machines of theirs only (empty = all of them).
    void open(const QStringList& commands, const QStringList& machines = {});
    void openRollout(const QString& id);

    // The pushes that were for every one of `machines`, newest first: id and what each did.
    struct Shared
    {
        QString command;
        QString title;
    };

    QList<Shared> shared(const QStringList& machines) const;

    void setNames(const ScriptNames* names) { m_names = names; }

    // How many of the machines the console knows a command is for, and whether they are done as far as the list says.
    int targeted(const QJsonObject& command) const;           // counted once for each list of machines
    QStringList machinesOf(const QJsonObject& command) const; // those it is for, as far as they are known
    static bool looksComplete(const QJsonObject& command, int targeted);
    void lookForComplete(); // at every poll
    static notify::Notification notice(const QString& command, const results::Report& r);

signals:
    void notificationRaised(const updraft::notify::Notification& n);

private:
    int count(const QJsonObject& targets) const;
    mutable QHash<QString, int> m_targeted; // by command
    mutable quint64 m_round = 0;            // of the machines these were counted in
    std::function<void(const Wanted&)> m_show;
    static bool targets(const QJsonObject& command, const QJsonObject& machine);
    void count(const QString& command);

    QtFleetClient* m_client;
    const ScriptNames* m_names = nullptr;
    PlanOf m_plans;
    bool m_seenOnce = false;
    QSet<QString> m_waiting; // seen unfinished in this session, not announced yet
    QHash<QString, std::shared_ptr<results::Collector>> m_counting;
};

} // namespace updraft::fleet_ui
