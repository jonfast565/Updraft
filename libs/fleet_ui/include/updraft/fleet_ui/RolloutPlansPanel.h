#pragma once
#include "updraft/fleet_ui/Export.h"
#include "updraft/rollout/Judge.h"

#include <QComboBox>
#include <QFrame>
#include <QLabel>
#include <QPushButton>
#include <QTableWidget>

namespace updraft::fleet_ui {

// One plan as the panel shows it: the plan, what the state machine says, or why it can't say anything.
struct RolloutView {
    rollout::Plan plan;
    std::optional<rollout::Observation> seen;
    QString problem;        // no judgement possible: not connected, another server, an old server
    std::optional<rollout::Verdict> verdict() const { return seen ? std::optional(rollout::Judge::evaluate(plan, *seen)) : std::nullopt; }
};

// The staged rollouts at the top of the Rollouts page: the chosen plan's rings with their counts, and the one thing that
// can be done now. It only shows what rollout::Judge says and asks; it decides, signs and saves nothing.
class UPDRAFT_FLEET_UI_EXPORT RolloutPlansPanel : public QFrame {
    Q_OBJECT
public:
    explicit RolloutPlansPanel(QWidget *parent = nullptr);
    void setPlans(const QList<RolloutView> &plans, const QStringList &refused);   // refused: "file: reason"
    QString selected() const { return m_plans->currentData().toString(); }
    void select(const QString &id);
    // The console puts signed policies where machines look; `byServer`: the fleet server signs and publishes in one step, so nothing is left over.
    void setPublishes(bool on, bool byServer = false) { m_publishes = on; m_again = on && !byServer; show(current()); }

    static QString guardText(const rollout::GuardRail &g);

    QComboBox *plans() const { return m_plans; }
    QTableWidget *rings() const { return m_rings; }
    QLabel *status() const { return m_status; }
    QLabel *note() const { return m_note; }
    QLabel *refused() const { return m_refused; }
    QPushButton *action() const { return m_action; }     // sign the next ring, or override and sign it
    QPushButton *createButton() const { return m_create; }
    QPushButton *editButton() const { return m_edit; }
    QPushButton *deleteButton() const { return m_delete; }
    QPushButton *publishButton() const { return m_publish; }
    QPushButton *recallButton() const { return m_recall; }
    QPushButton *rollbackButton() const { return m_rollback; }
    QPushButton *resultsButton() const { return m_results; }

signals:
    void createRequested();
    void editRequested(const QString &id);
    void deleteRequested(const QString &id);
    void signRequested(const QString &id);
    void recallRequested(const QString &id);
    void publishRequested(const QString &id);   // the signed policy, once more
    void rollbackRequested(const QString &product);
    void selectionChanged(const QString &id);
    void resultsRequested(const QString &id);   // the whole rollout, ring by ring

protected:
    void changeEvent(QEvent *e) override;

private:
    enum Col { Name, State, Healthy, Failed, Refused, Waiting, Soak, Guard, ColCount };
    const RolloutView *current() const;
    void show(const RolloutView *v);
    void showRings(const RolloutView &v, const std::optional<rollout::Verdict> &verdict);
    void showActions(const RolloutView &v, const std::optional<rollout::Verdict> &verdict);
    void showStatus(const RolloutView &v, const std::optional<rollout::Verdict> &verdict);

    QList<RolloutView> m_views;
    QComboBox *m_plans;
    QTableWidget *m_rings;
    QLabel *m_change, *m_status, *m_note, *m_refused;
    QFrame *m_callout;
    QPushButton *m_action, *m_create, *m_edit, *m_delete, *m_recall, *m_rollback, *m_results, *m_publish;
    bool m_publishes = false, m_again = false;
};

} // namespace updraft::fleet_ui
