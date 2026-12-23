#include "updraft/fleet_ui/RolloutPlansPanel.h"
#include "updraft/ui_style/InfoBubble.h"
#include "updraft/ui_style/Theme.h"

#include <QEvent>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QSignalBlocker>
#include <QStyle>
#include <QVBoxLayout>

namespace updraft::fleet_ui {

using rollout::Phase;
using rollout::RingState;
using ui_style::Tone;

namespace {

QString q(const std::string &s) { return QString::fromStdString(s); }

Tone toneOf(RingState::State s)
{
    switch (s) {
    case RingState::State::Passed: return Tone::Success;
    case RingState::State::Halted: return Tone::Danger;
    case RingState::State::Waiting: return Tone::Warning;
    case RingState::State::Soaking: return Tone::Accent;
    default: return Tone::Neutral;
    }
}

Tone toneOf(const std::optional<rollout::Verdict> &v)
{
    if (!v) return Tone::Warning;
    return v->phase == Phase::Halted ? Tone::Danger : v->phase == Phase::Waiting ? Tone::Warning : v->phase == Phase::Soaking ? Tone::Accent : Tone::Success;
}

QString waitingText(const RingState &s)
{
    if (!s.waitingKnown) return s.waiting ? QStringLiteral("%1 or more").arg(s.waiting) : QStringLiteral("Not known");
    return (s.waitingEstimate ? QStringLiteral("About %1") : QStringLiteral("%1")).arg(s.waiting);
}

} // namespace

RolloutPlansPanel::RolloutPlansPanel(QWidget *parent)
    : QFrame(parent), m_plans(new QComboBox), m_rings(new QTableWidget(0, ColCount)), m_change(new QLabel), m_status(new QLabel), m_note(new QLabel), m_refused(new QLabel),
      m_callout(new QFrame), m_action(new QPushButton), m_create(new QPushButton(QStringLiteral("New rollout…"))), m_edit(new QPushButton(QStringLiteral("Edit…"))),
      m_delete(new QPushButton(QStringLiteral("Delete…"))), m_recall(new QPushButton(QStringLiteral("Recall version…"))), m_rollback(new QPushButton(QStringLiteral("Roll back…"))),
      m_results(new QPushButton(QStringLiteral("Results…"))), m_publish(new QPushButton(QStringLiteral("Publish again")))
{
    setObjectName(QStringLiteral("card"));
    m_plans->setAccessibleName(QStringLiteral("Staged rollout"));
    m_plans->setMinimumWidth(240);
    m_rings->setAccessibleName(QStringLiteral("Rings"));
    m_status->setAccessibleName(QStringLiteral("Rollout status"));
    m_note->setAccessibleName(QStringLiteral("How rings advance"));
    m_refused->setAccessibleName(QStringLiteral("Unreadable rollout files"));
    m_recall->setToolTip(QStringLiteral("Signs a recall into the policy: machines on this version go back to the one before"));
    m_rollback->setToolTip(QStringLiteral("Signs a roll back that lasts until a machine's next policy check; a recall lasts"));
    for (QLabel *l : {m_change, m_status, m_note, m_refused}) l->setWordWrap(true);
    m_note->setProperty("muted", true);
    m_change->setProperty("muted", true);

    m_rings->setHorizontalHeaderLabels({"Ring", "State", "Healthy", "Failed", "Refused", "Waiting", "Soak", "Guard rail"});
    m_rings->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_rings->setSelectionMode(QAbstractItemView::SingleSelection);
    m_rings->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_rings->setTabKeyNavigation(false);   // Tab leaves the table for the buttons
    m_rings->verticalHeader()->hide();
    m_rings->verticalHeader()->setDefaultSectionSize(30);
    m_rings->setShowGrid(false);
    m_rings->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_rings->horizontalHeader()->setSectionResizeMode(Name, QHeaderView::Stretch);
    m_rings->horizontalHeaderItem(Waiting)->setToolTip(QStringLiteral("Not reported yet, offline, still running or unknown. Never counted as healthy."));
    m_rings->horizontalHeaderItem(Refused)->setToolTip(QStringLiteral("The machine's owner does not allow this. Neither healthy nor failed."));
    m_rings->setItemDelegateForColumn(State, new ui_style::StatusBadgeDelegate(m_rings, [](const QModelIndex &i) { return Tone(i.data(Qt::UserRole).toInt()); }));

    auto *head = new QHBoxLayout;
    auto *title = new QLabel(QStringLiteral("<b>Staged rollouts</b>"));
    head->addWidget(title);
    head->addWidget(m_plans);
    head->addStretch(1);
    for (QPushButton *b : {m_edit, m_delete, m_create}) head->addWidget(b);
    m_callout->setObjectName(QStringLiteral("callout"));
    auto *cl = new QVBoxLayout(m_callout);
    cl->setContentsMargins(12, 8, 12, 8);
    cl->addWidget(m_status);
    auto *foot = new QHBoxLayout;
    foot->addLayout(ui_style::InfoBubble::beside(m_note, QStringLiteral("staged rollouts"),
                                                QStringLiteral("A new version or a script goes to a few machines first, and to more when those stay healthy. "
                                                               "Each ring advances only when someone signs it: the fleet server holds no key.")), 1);
    m_results->setAccessibleName(QStringLiteral("Results of this rollout on all its machines"));
    connect(m_results, &QPushButton::clicked, this, [this] { emit resultsRequested(selected()); });
    for (QPushButton *b : {m_results, m_publish, m_rollback, m_recall, m_action}) foot->addWidget(b);
    auto *l = new QVBoxLayout(this);
    l->setContentsMargins(14, 12, 14, 12);
    l->addLayout(head);
    l->addWidget(m_refused);
    l->addWidget(m_change);
    l->addWidget(m_callout);
    l->addWidget(m_rings);
    l->addLayout(foot);

    connect(m_plans, &QComboBox::currentIndexChanged, this, [this] { show(current()); emit selectionChanged(selected()); });
    connect(m_create, &QPushButton::clicked, this, &RolloutPlansPanel::createRequested);
    connect(m_edit, &QPushButton::clicked, this, [this] { emit editRequested(selected()); });
    connect(m_delete, &QPushButton::clicked, this, [this] { emit deleteRequested(selected()); });
    connect(m_action, &QPushButton::clicked, this, [this] { emit signRequested(selected()); });
    m_publish->setToolTip(QStringLiteral("Puts the signed policy where machines look, and checks that it is there"));
    connect(m_publish, &QPushButton::clicked, this, [this] { emit publishRequested(selected()); });
    connect(m_recall, &QPushButton::clicked, this, [this] { emit recallRequested(selected()); });
    connect(m_rollback, &QPushButton::clicked, this, [this] { if (const auto *v = current(); v && v->plan.version) emit rollbackRequested(q(v->plan.version->product)); });
    setPlans({}, {});
}

QString RolloutPlansPanel::guardText(const rollout::GuardRail &g)
{
    return QStringLiteral("At most %1% of %2+").arg(g.maxFailurePercent).arg(g.minResults);
}

const RolloutView *RolloutPlansPanel::current() const
{
    for (const RolloutView &v : m_views) if (q(v.plan.id) == selected()) return &v;
    return nullptr;
}

void RolloutPlansPanel::select(const QString &id) { if (const int i = m_plans->findData(id); i >= 0) m_plans->setCurrentIndex(i); }

void RolloutPlansPanel::setPlans(const QList<RolloutView> &plans, const QStringList &refused)
{
    const QString keep = selected();
    m_views = plans;
    {
        const QSignalBlocker block(m_plans);
        m_plans->clear();
        for (const RolloutView &v : plans) m_plans->addItem(q(v.plan.name), q(v.plan.id));
        if (const int i = m_plans->findData(keep); i >= 0) m_plans->setCurrentIndex(i);
    }
    m_plans->setVisible(!plans.isEmpty());
    m_refused->setVisible(!refused.isEmpty());
    m_refused->setText(QStringLiteral("Not shown, because the file can't be trusted: %1").arg(refused.join(QStringLiteral("; "))).toHtmlEscaped());
    show(current());
}

void RolloutPlansPanel::show(const RolloutView *v)
{
    for (QWidget *w : std::initializer_list<QWidget *>{m_change, m_callout, m_rings, m_action, m_edit, m_delete}) w->setVisible(v != nullptr);
    m_recall->setVisible(false);
    m_publish->setVisible(false);
    m_rollback->setVisible(false);
    m_note->setText(QStringLiteral("A ring advances only when someone signs it."));
    if (!v) return;
    const auto verdict = v->verdict();
    m_change->setText(q(v->plan.change()).toHtmlEscaped());
    m_change->setVisible(v->plan.name != v->plan.change());
    showRings(*v, verdict);
    showStatus(*v, verdict);
    showActions(*v, verdict);
}

void RolloutPlansPanel::showRings(const RolloutView &v, const std::optional<rollout::Verdict> &verdict)
{
    const int keep = m_rings->currentRow();
    m_rings->setRowCount(int(v.plan.rings.size()));
    for (int i = 0; i < int(v.plan.rings.size()); ++i) {
        const RingState s = verdict ? verdict->rings[std::size_t(i)] : RingState{};
        const bool open = verdict && i <= verdict->current, wasSigned = i < int(v.plan.signedRings.size());
        const auto set = [&](int col, const QString &text) { auto *it = new QTableWidgetItem(text); m_rings->setItem(i, col, it); return it; };
        const auto count = [&](int n) { return open ? QString::number(n) : QStringLiteral("–"); };
        set(Name, q(v.plan.ringName(i)));
        set(State, verdict ? q(s.stateText()) : wasSigned ? QStringLiteral("Signed") : QStringLiteral("Not signed"))->setData(Qt::UserRole, int(toneOf(s.state)));
        set(Healthy, count(s.healthy));
        set(Failed, count(s.failed));
        set(Refused, count(s.refused));
        set(Waiting, open ? waitingText(s) : QStringLiteral("–"));
        const int soak = v.plan.rings[std::size_t(i)].soakMinutes;
        set(Soak, s.state == RingState::State::Soaking ? QStringLiteral("%1 left").arg(q(rollout::Judge::duration(s.left)))
                  : soak == 0 ? QStringLiteral("None") : q(rollout::Judge::duration(std::chrono::minutes(soak))));
        set(Guard, guardText(v.plan.rings[std::size_t(i)].guard));
    }
    if (keep >= 0 && keep < m_rings->rowCount()) m_rings->selectRow(keep);
    const int shown = std::min(5, m_rings->rowCount());
    m_rings->setFixedHeight(m_rings->horizontalHeader()->sizeHint().height() + shown * m_rings->verticalHeader()->defaultSectionSize() + 6);
}

void RolloutPlansPanel::showStatus(const RolloutView &v, const std::optional<rollout::Verdict> &verdict)
{
    QString text = verdict ? QStringLiteral("<b>%1.</b> %2").arg(q(verdict->phaseText()).toHtmlEscaped(), q(verdict->reason).toHtmlEscaped())
                           : QStringLiteral("<b>Can't judge this rollout.</b> %1").arg(v.problem.toHtmlEscaped());
    if (verdict && verdict->phase == Phase::Halted) text += QStringLiteral("<br>") + q(rollout::Judge::haltNote(v.plan)).toHtmlEscaped();
    if (verdict && v.seen->already > 0)
        text += QStringLiteral("<br>%1 machine(s) already had this version and are not counted.").arg(v.seen->already);
    if (verdict && v.plan.version && verdict->phase == Phase::Waiting && !m_publishes)
        text += QStringLiteral("<br>Machines see a ring once you publish the signed policy file: %1").arg(q(v.plan.version->policyFile).toHtmlEscaped());
    m_status->setText(text);
    m_callout->setStyleSheet(ui_style::calloutStyle(toneOf(verdict), palette()));
}

void RolloutPlansPanel::showActions(const RolloutView &v, const std::optional<rollout::Verdict> &verdict)
{
    m_edit->setVisible(!v.plan.started());
    const bool halted = verdict && verdict->phase == Phase::Halted;
    m_recall->setVisible(halted && v.plan.version);
    m_publish->setVisible(m_publishes && v.plan.version && v.plan.started());
    m_rollback->setVisible(halted && v.plan.version);
    if (v.plan.version) {
        m_recall->setText(QStringLiteral("Recall %1…").arg(q(v.plan.version->version)));
        m_rollback->setText(QStringLiteral("Roll back %1…").arg(q(v.plan.version->product)));
    }
    const bool over = verdict && !verdict->canSign() && verdict->canOverride();
    m_action->setVisible(verdict && verdict->next >= 0);
    m_action->setEnabled(verdict && (verdict->canSign() || over));
    m_action->setObjectName(over ? QString() : QStringLiteral("primary"));   // an override never looks like the way forward
    m_action->style()->unpolish(m_action);
    m_action->style()->polish(m_action);
    if (verdict && verdict->next >= 0) m_action->setText((over ? QStringLiteral("Override and sign ring %1…") : QStringLiteral("Sign ring %1…")).arg(verdict->next + 1));
}

void RolloutPlansPanel::changeEvent(QEvent *e)
{
    QFrame::changeEvent(e);
    if (e->type() == QEvent::PaletteChange) show(current());
}

} // namespace updraft::fleet_ui
