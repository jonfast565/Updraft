#pragma once
#include "updraft/fleet_ui/DialogHost.h"
#include "updraft/fleet_ui/ResultsView.h"
#include "updraft/ui_style/Notifier.h"

#include <QHash>
#include <QPointer>
#include <QSet>

namespace updraft::fleet_ui {

// Opens the one Results view for any push, and says once when a push of several machines is complete.
class UPDRAFT_FLEET_UI_EXPORT ResultsDesk : public QObject {
    Q_OBJECT
public:
    using PlanOf = std::function<std::optional<rollout::Plan>(const QString &id)>;

    ResultsDesk(QtFleetClient *client, DialogHost *host, QObject *parent = nullptr);
    void setPlans(PlanOf plans) { m_plans = std::move(plans); }
    // What a window shows: these commands on these machines, or the rollout `plan` gives.
    struct Wanted { QStringList commands, machines; ResultsWatcher::Plan plan; };
    void setShow(std::function<void(const Wanted &)> show) { m_show = std::move(show); }   // in place of a widget; open() is null then
    // In a window: of these commands, for these machines of theirs only (empty = all of them).
    ResultsWindow *open(const QStringList &commands, const QStringList &machines = {});
    ResultsWindow *openRollout(const QString &id);
    ResultsWindow *window() const { return m_open; }   // the newest one still open

    // The pushes that were for every one of `machines`, newest first: id and what each did.
    struct Shared { QString command, title; };
    static QList<Shared> shared(const QJsonArray &commands, const QJsonArray &machines, const QStringList &ids);

    // How many of the machines the console knows a command is for, and whether they are done as far as the list says.
    static int targeted(const QJsonObject &command, const QJsonArray &machines);
    static bool looksComplete(const QJsonObject &command, int targeted);
    void lookForComplete();                            // at every poll
    static notify::Notification notice(const QString &command, const results::Report &r);

signals:
    void notificationRaised(const updraft::notify::Notification &n);

private:
    std::function<void(const Wanted &)> m_show;
    static bool targets(const QJsonObject &command, const QJsonObject &machine);
    ResultsWindow *make();
    void count(const QString &command);

    QtFleetClient *m_client;
    DialogHost *m_host;
    PlanOf m_plans;
    QPointer<ResultsWindow> m_open;
    bool m_seenOnce = false;
    QSet<QString> m_waiting;                           // seen unfinished in this session, not announced yet
    QHash<QString, std::shared_ptr<results::Collector>> m_counting;
};

} // namespace updraft::fleet_ui
