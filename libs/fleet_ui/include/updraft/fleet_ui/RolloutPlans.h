#pragma once
#include "updraft/keys/SigningKey.h"
#include "updraft/fleet_ui/Publishing.h"
#include "updraft/fleet_ui/QtFleetClient.h"
#include "updraft/fleet_ui/RolloutPlansPanel.h"
#include "updraft/fleet_ui/SignQuestion.h"
#include "updraft/fleet/CommandKeys.h"
#include "updraft/publish/PlanStore.h"
#include "updraft/publish/RingSigner.h"
#include "updraft/ui_style/Notifier.h"
#include "updraft/ui_style/Theme.h"

#include <QHash>
#include <QSet>
#include <QStringList>

namespace updraft::fleet_ui {

// Keeps the staged rollouts current while the console runs. At every poll it asks the server what the machines of each
// open plan reported, has rollout::Judge look at it, saves a halt or the end, and announces a halt or that the next ring can be signed. It signs only from
// signRing(), once, for a person who gave a key file; nothing here advances a ring on its own.
class UPDRAFT_FLEET_UI_EXPORT RolloutPlans : public QObject {
    Q_OBJECT
public:
    RolloutPlans(QtFleetClient *client, const QString &dir, QObject *parent = nullptr);
    RolloutPlansPanel *panel();                            // made when it is first asked for; the caller puts it into a page
    // How a person is asked. Until a window sets its own sheets, these are dialogs over the panel.
    struct Ask {
        std::function<void(const rollout::Inventory &inv, const rollout::Plan &draft, std::function<void(const rollout::Plan &)> save)> plan;
        SignQuestion::Ask sign;
        SureQuestion::Ask sure;
    };
    void setAsk(Ask ask) { m_ask = std::move(ask); }
    const QList<RolloutView> &views() const { return m_views; }
    const QStringList &refused() const { return m_refused; }       // "file: reason"
    bool publishes() const { return m_publishing && m_publishing->on(); }
    rollout::Inventory inventory() const;
    void setPublishing(Publishing *publishing);   // signed policies go there; without one a person copies them
    void askCreateFor(const QString &product, const QString &version);   // a new rollout of what was just released
    void setKeys(const fleet::CommandKeys &keys) { m_keys = keys; }   // the operators' keys file
    const publish::PlanStore &store() const { return m_store; }
    const RolloutView *view(const QString &id) const;

    void refresh();                                        // reads the plans again and asks the server about them
    bool save(rollout::Plan plan);                         // a new plan, or an edited one that has not started
    void remove(const QString &id);
    void askCreate();
    void askCreateFrom(const rollout::Plan &draft, std::function<void()> saved = {});   // with this change filled in
    void askEdit(const QString &id);
    void askDelete(const QString &id);
    void askSign(const QString &id);
    void askRecall(const QString &id);
    void publishAgain(const QString &id);

    // What the person was shown when they decided; signing is refused when it no longer holds.
    struct Decision { keys::KeyRef key; QString reason; std::string phase; std::vector<int> failures; };
    void signRing(const QString &id, const Decision &d);
    void recall(const QString &id, const keys::KeyRef &which);
    rollout::Plan fresh() const;   // a new plan with the policy file, channel and rings of this server's newest version rollout
    static notify::Notification haltNotice(const rollout::Plan &p, const rollout::Verdict &v);
    static notify::Notification readyNotice(const rollout::Plan &p, const rollout::Verdict &v);

signals:
    void changed();                                        // the plans, or what is known about them
    void saved(const QString &id);
    void notice(const QString &text, updraft::ui_style::Tone tone);
    void notificationRaised(const updraft::notify::Notification &n);
    void rollbackRequested(const QString &product);

private:
    using Seen = std::function<void(const rollout::Observation &o, const rollout::Inventory &inv)>;
    void withCurrentPolicy(std::function<void()> then);    // the working copy brought up to date first
    bool publishes(const rollout::Plan &p) const { return m_publishing && m_publishing->on() && p.version; }
    void look(const rollout::Plan &plan, const Decision &d);
    // Puts the plan's signed policy where machines look; `signedText` is what was done before that.
    void publish(const QString &id, const publish::PolicyFile &policy, const std::string &publicKey, const QString &signedText);
    QString overtaken(const QString &id, const publish::PolicyFile &ours, const publish::PolicyFile &theirs);   // what to tell the person
    std::string signerOf(const publish::PolicyFile &policy) const;
    void recallNow(const QString &id, const keys::KeyRef &which);
    void load();
    void observe(const RolloutView &v);
    void judge(const QString &id, std::int64_t revision, int status, const QJsonObject &body);
    void announce(const rollout::Plan &p, const rollout::Verdict &v);
    void lookAgain(const rollout::Plan &p, Seen then);     // machines and reports, fetched now rather than from the last poll
    void signSeen(rollout::Plan plan, const Decision &d, const rollout::Observation &o, const rollout::Inventory &inv, qint64 lastSerial);
    void sendNext(rollout::Plan plan, std::vector<std::string> envelopes, std::size_t at, std::vector<std::string> lost, QString problem);
    void finish(const QString &id, const QString &text, ui_style::Tone tone);
    Ask dialogs();

    QtFleetClient *m_client;
    publish::PlanStore m_store;
    RolloutPlansPanel *m_panel = nullptr;
    Ask m_ask;
    QList<RolloutView> m_views;
    QStringList m_refused;
    struct Known { rollout::Phase phase; std::size_t rings; };   // rings: how many were signed
    QHash<QString, Known> m_known;    // plans judged in this session, as they were then
    QSet<QString> m_signing;          // not polled while their commands are on the way
    fleet::CommandKeys m_keys;
    Publishing *m_publishing = nullptr;
    std::string m_publicKey;          // of the key that signed last: what is published is checked with it
};

} // namespace updraft::fleet_ui
