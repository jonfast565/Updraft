// +--------------------------------------------------------------------------------------------------+
// | File:        StagedDesk.h                                                                        |
// | Description: The staged rollouts: the chosen one's rings with their counts, and what can be done |
// |              now.                                                                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/console_core/RolloutPlans.h"
#include "updraft/console_core/RolloutView.h"
#include "updraft/fleet_forms/PushPlanner.h"
#include "updraft/fleet_forms/RowsModel.h"
#include "updraft/fleet_ui/Export.h"
#include "updraft/keys/State.h"
#include "updraft/rollout/Plan.h"
#include "updraft/ui_style/Theme.h"

#include <QObject>

namespace updraft::fleet_ui
{

class ConsoleCore;

// The staged rollouts: the chosen one's rings with their counts, and what can be done now. It shows what rollout::Judge
// says and asks; RolloutPlans approves and saves.
class UPDRAFT_FLEET_UI_EXPORT StagedDesk : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by RolloutsDesk")
    Q_PROPERTY(updraft::quick_style::RowsModel* list READ list CONSTANT FINAL) // text, line, tone
    Q_PROPERTY(updraft::quick_style::RowsModel* rings READ rings CONSTANT
                   FINAL) // name, stands, tone, healthy, failed, refused, waiting, soak, guard
    Q_PROPERTY(QString chosen READ chosen WRITE choose NOTIFY changed FINAL)
    Q_PROPERTY(QString name READ name NOTIFY changed FINAL)
    Q_PROPERTY(QString change READ change NOTIFY changed FINAL) // "" when the name says it
    Q_PROPERTY(QString phase READ phase NOTIFY changed FINAL)
    Q_PROPERTY(int tone READ tone NOTIFY changed FINAL)
    Q_PROPERTY(QString reason READ reason NOTIFY changed FINAL)
    Q_PROPERTY(QStringList notes READ notes NOTIFY changed FINAL)
    Q_PROPERTY(QString refused READ refused NOTIFY changed FINAL) // files that can't be trusted
    Q_PROPERTY(QString approve READ approve NOTIFY changed FINAL) // what the button says, "" for no button
    Q_PROPERTY(bool overrides READ overrides NOTIFY changed FINAL)
    Q_PROPERTY(QString whyNotApprove READ whyNotApprove NOTIFY changed FINAL)
    Q_PROPERTY(QString whyNot READ whyNot NOTIFY changed FINAL) // the role doesn't allow changes
    Q_PROPERTY(bool mayEdit READ mayEdit NOTIFY changed FINAL)
    Q_PROPERTY(bool mayPublish READ mayPublish NOTIFY changed FINAL)
    Q_PROPERTY(QString recall READ recall NOTIFY changed FINAL) // the menu's words, "" when there is nothing to recall
    Q_PROPERTY(QString rollBack READ rollBack NOTIFY changed FINAL)
public:
    explicit StagedDesk(ConsoleCore* core, QObject* parent = nullptr);
    void setPlans(RolloutPlans* plans);

    RolloutPlans* plans() const { return m_plans; }

    // Who a roll back is for first: the machines that report the version, or the groups that got it.
    static PushTarget received(const rollout::Plan& p, const rollout::Inventory& inv);

    RowsModel* list() { return &m_list; }

    RowsModel* rings() { return &m_rings; }

    QString chosen() const { return m_chosen; }

    void choose(const QString& id);
    QString name() const;
    QString change() const;
    QString phase() const;
    int tone() const;
    QString reason() const;
    QStringList notes() const;
    QString refused() const;
    QString approve() const;
    bool overrides() const;
    QString whyNotApprove() const;
    QString whyNot() const;
    bool mayEdit() const;
    bool mayPublish() const;
    QString recall() const;
    QString rollBack() const;

    Q_INVOKABLE void create();
    Q_INVOKABLE void askToApprove();
    Q_INVOKABLE void edit();
    Q_INVOKABLE void remove();
    Q_INVOKABLE void publishAgain();
    Q_INVOKABLE void askToRecall();
    Q_INVOKABLE void askToRollBack();
    Q_INVOKABLE void showResults();

signals:
    void changed();

private:
    static QString q(const std::string& s);
    static ui_style::Tone toneOf(rollout::RingState::State s);
    static ui_style::Tone toneOf(const std::optional<rollout::Verdict>& v);

    const RolloutView* view() const;
    std::optional<rollout::Verdict> verdict() const;
    bool halted() const;
    void refresh();
    void putRings();
    static QVariantMap ringRow(const rollout::Plan& plan, int i, const std::optional<rollout::Verdict>& now);
    static QString waitingText(const rollout::RingState& state);
    static QString soakText(const rollout::Ring& ring, const rollout::RingState& state);
    static QString guardText(const rollout::Ring& ring);
    void withRole(void (RolloutPlans::*what)(const QString&));
    ConsoleCore* m_core;
    RolloutPlans* m_plans = nullptr;
    RowsModel m_list;
    RowsModel m_rings;
    QString m_chosen;
};

} // namespace updraft::fleet_ui
