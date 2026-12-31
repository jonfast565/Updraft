// +--------------------------------------------------------------------------------------------------+
// | File:        RolloutPlans.h                                                                      |
// | Description: Keeps the staged rollouts current while the console runs.                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/console_core/ApprovalQuestion.h"
#include "updraft/console_core/Export.h"
#include "updraft/console_core/Publishing.h"
#include "updraft/console_core/RolloutView.h"
#include "updraft/fleet/ApprovedBy.h"
#include "updraft/fleet/Approver.h"
#include "updraft/fleet/Rights.h"
#include "updraft/fleet_forms/PrivateScripts.h"
#include "updraft/fleet_forms/QtFleetClient.h"
#include "updraft/fleet_forms/SureQuestion.h"
#include "updraft/keys/KeyRef.h"
#include "updraft/publish/PlanStore.h"
#include "updraft/publish/PolicyChanges.h"
#include "updraft/publish/PolicyFile.h"
#include "updraft/publish/RingResult.h"
#include "updraft/rollout/Inventory.h"
#include "updraft/ui_style/Notification.h"
#include "updraft/ui_style/Theme.h"

#include <QHash>
#include <QPointer>
#include <QSet>
#include <QStringList>

namespace updraft::fleet_ui
{

// Keeps the staged rollouts current while the console runs. At every poll it asks the server what the machines of each
// open plan reported, has rollout::Judge look at it, saves a halt or the end, and announces a halt or that the next
// ring can be approved. It approves only from approveRing(), once, for a person who gave a key or, where the fleet
// server approves, is signed in to it; nothing here advances a ring on its own.
class UPDRAFT_CONSOLE_CORE_EXPORT RolloutPlans : public QObject
{
    Q_OBJECT
public:
    RolloutPlans(QtFleetClient* client, const QString& dir, QObject* parent = nullptr);

    // What a machine is called, and which of them nobody vouched for ("" = all are).
    struct Names
    {
        std::function<QString(const std::string& id)> of;
        std::function<QString(const std::vector<std::string>& ids)> doubts;
    };

    void setNames(Names names) { m_names = std::move(names); }

    void setPrivate(PrivateScripts* scripts) { m_private = scripts; } // seals the scripts it sends

    // How a person is asked. What has no sheet is neither saved, approved nor deleted.
    struct Ask
    {
        std::function<void(const rollout::Inventory& inv, const rollout::Plan& draft,
                           std::function<void(const rollout::Plan&)> save)>
            plan;
        ApprovalQuestion::Ask approve;
        SureQuestion::Ask sure;
    };

    void setAsk(Ask ask) { m_ask = std::move(ask); }

    const QList<RolloutView>& views() const { return m_views; }

    const QStringList& refused() const { return m_refused; } // "file: reason"

    bool publishes() const { return m_publishing && m_publishing->on(); }

    bool byServer() const
    {
        return publishes() && m_publishing->byServer();
    } // the fleet server approves versions, nobody's key

    rollout::Inventory inventory() const;
    void setPublishing(Publishing* publishing); // approved policies go there; without one a person copies them
    void askCreateFor(const QString& product, const QString& version); // a new rollout of what was just released

    void setTrust(const Trust& trust) { m_trust = trust; } // who may approve what

    const publish::PlanStore& store() const { return m_store; }

    const RolloutView* view(const QString& id) const;

    void refresh();                // reads the plans again and asks the server about them
    bool save(rollout::Plan plan); // a new plan, or an edited one that has not started
    void remove(const QString& id);
    void askCreate();
    void askCreateFrom(const rollout::Plan& draft, std::function<void()> saved = {}); // with this change filled in
    void askEdit(const QString& id);
    void askDelete(const QString& id);
    void askApprove(const QString& id);
    void askRecall(const QString& id);
    void publishAgain(const QString& id);

    // What the person was shown when they decided; approving is refused when it no longer holds.
    struct Decision
    {
        keys::KeyRef key;
        QString reason;
        std::string phase;
        std::vector<int> failures;
        std::vector<std::string> machines = {};
    }; // as they were shown

    void approveRing(const QString& id, const Decision& d);
    // `back`: the older versions the person was shown and approves for; another one in the policy by then stops it.
    void recall(const QString& id, const keys::KeyRef& which, const std::vector<std::string>& back);
    rollout::Plan
    fresh() const; // a new plan with the policy file, channel and rings of this server's newest version rollout
    static notify::Notification haltNotice(const rollout::Plan& p, const rollout::Verdict& v);
    static notify::Notification readyNotice(const rollout::Plan& p, const rollout::Verdict& v);

signals:
    void changed(); // the plans, or what is known about them
    void saved(const QString& id);
    void notice(const QString& text, updraft::ui_style::Tone tone);
    void notificationRaised(const updraft::notify::Notification& n);

private:
    using Seen = std::function<void(const rollout::Observation& o, const rollout::Inventory& inv)>;

    static QString q(const std::string& s);

    void withCurrentPolicy(std::function<void()> then); // the working copy brought up to date first

    bool publishes(const rollout::Plan& p) const { return m_publishing && m_publishing->on() && p.version; }

    bool byServer(const rollout::Plan& p) const
    {
        return publishes(p) && m_publishing->byServer();
    } // no key here: the fleet server approves

    void look(const rollout::Plan& plan, const Decision& d);
    QString whom(const std::vector<std::string>& ids) const; // "web01, db02 and 3 more"
    // Has the fleet server make these changes to the policy at `file`, which was `before`. `then` gets the new one; it
    // is written there.
    using Changed = std::function<void(const publish::PolicyFile& policy, const QString& warnings)>;
    void askServer(const QString& id, const std::string& file, const publish::PolicyFile& before,
                   const publish::PolicyChanges& changes, Changed then);
    void askRecallOf(const RolloutView& v);
    QString recallSummary(const rollout::Plan& plan, const QString& older, bool done,
                          bool goesBack) const; // `done`: recalled already; `goesBack`: machines may go to `older`
    void recallByServer(const QString& id, const keys::KeyRef& which, const std::vector<std::string>& back);
    static std::vector<std::string> wayBack(const publish::PolicyFile& policy, const rollout::Plan& p);
    // Puts the plan's approved policy where machines look; `signedText` is what was done before that.
    void publish(const QString& id, const publish::PolicyFile& policy, const QString& signedText);
    QString overtaken(const QString& id, const publish::PolicyFile& ours,
                      const publish::PolicyFile& theirs); // what to tell the person
    void recallNow(const QString& id, const keys::KeyRef& which, const std::vector<std::string>& back);
    void load();
    static void keepSeen(const QList<RolloutView>& before, RolloutView* view); // of the same plan, unchanged
    void observe(const RolloutView& v);
    void judge(const QString& id, std::int64_t revision, int status, const QJsonObject& body);
    void announce(const rollout::Plan& p, const rollout::Verdict& v);
    void lookAgain(const rollout::Plan& p,
                   Seen then); // machines and reports, fetched now rather than from the last poll
    void approveSeen(rollout::Plan plan, const Decision& decision, const rollout::Observation& observation,
                     const rollout::Inventory& inventory, const base::Json& commands);
    void publishByServer(const QString& id, const std::string& file, const publish::PolicyFile& before,
                         const publish::RingResult& result);
    void completeHere(const QString& id, const rollout::Plan& plan, publish::RingResult result);
    void sendNext(rollout::Plan plan, std::vector<std::string> envelopes, std::size_t at, std::vector<std::string> lost,
                  QString problem);
    void finish(const QString& id, const QString& text, ui_style::Tone tone);

    QtFleetClient* m_client;
    QPointer<PrivateScripts> m_private;
    publish::PlanStore m_store;
    Ask m_ask;
    Names m_names;
    QList<RolloutView> m_views;
    QStringList m_refused;

    struct Known
    {
        rollout::Phase phase;
        std::size_t rings;
    }; // rings: how many were approved

    QHash<QString, Known> m_known; // plans judged in this session, as they were then
    QSet<QString> m_approving;     // not polled while their commands are on the way
    Trust m_trust;
    Publishing* m_publishing = nullptr;
};

} // namespace updraft::fleet_ui
