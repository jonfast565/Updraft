// +--------------------------------------------------------------------------------------------------+
// | File:        RestartController.h                                                                 |
// | Description: Restarts the agent has planned, for the person at the machine: a notification when  |
// |              one is planned, a window that stays in view for the last warning, and a menu item   |
// |              in between.                                                                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/client/RestartClient.h"
#include "updraft/client/RestartPlan.h"
#include "updraft/io/QtReactor.h"
#include "updraft/ui/Export.h"
#include "updraft/ui/RestartNotice.h"
#include "updraft/ui_style/Notifier.h"

#include <QAction>
#include <QObject>
#include <QPointer>
#include <QStringList>

#include <memory>
#include <optional>
#include <vector>

namespace updraft::ui
{

// Restarts the agent has planned, for the person at the machine: a notification when one is planned, a window that
// stays in view for the last warning, and a menu item in between.
class UPDRAFT_UI_EXPORT RestartController : public QObject
{
    Q_OBJECT
public:
    // `agents`: the agents' socket names, as QtAgentClient takes them.
    RestartController(const QStringList& agents, notify::Notifier* notifier, QObject* parent = nullptr,
                      int everyMs = 15000);
    ~RestartController() override;
    void start();

    QAction* menuAction() { return &m_action; } // hidden while nothing is planned

    RestartNotice* notice() const { return m_notice; }

private:
    void onPlan(client::RestartClient* from, const std::optional<client::RestartPlan>& plan);
    void forget();
    void open();
    void drop();
    void postpone(int minutes);
    static QDateTime at(const client::RestartPlan& p);

    io::QtReactor m_reactor; // before the clients, which run on it
    notify::Notifier* m_notifier;
    QAction m_action;
    std::vector<std::unique_ptr<client::RestartClient>> m_clients;
    client::RestartClient* m_from = nullptr; // whose plan is shown
    std::optional<client::RestartPlan> m_plan;
    base::TimePoint m_warnedFor{}; // the time the window was last opened for by itself
    QPointer<RestartNotice> m_notice;
};

} // namespace updraft::ui
