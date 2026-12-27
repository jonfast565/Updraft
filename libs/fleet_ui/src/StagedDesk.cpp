#include "updraft/fleet_ui/StagedDesk.h"

namespace updraft::fleet_ui
{

using rollout::Phase;
using rollout::RingState;
using rollout::Verdict;
using ui_style::Tone;

QString StagedDesk::q(const std::string& s)
{
    return QString::fromStdString(s);
}

Tone StagedDesk::toneOf(RingState::State s)
{
    switch (s)
    {
    case RingState::State::Passed:
        return Tone::Success;
    case RingState::State::Halted:
        return Tone::Danger;
    case RingState::State::Waiting:
        return Tone::Warning;
    case RingState::State::Soaking:
        return Tone::Accent;
    default:
        return Tone::Neutral;
    }
}

Tone StagedDesk::toneOf(const std::optional<Verdict>& v)
{
    if (!v)
    {
        return Tone::Warning;
    }

    return v->phase == Phase::Halted    ? Tone::Danger
           : v->phase == Phase::Waiting ? Tone::Warning
           : v->phase == Phase::Soaking ? Tone::Accent
                                        : Tone::Success;
}

StagedDesk::StagedDesk(ConsoleCore* core, QObject* parent)
    : QObject(parent),
      m_core(core),
      m_list({ "text", "line", "tone" }),
      m_rings({ "name", "stands", "tone", "healthy", "failed", "refused", "waiting", "soak", "guard" })
{
    connect(core->session(), &SessionController::changed, this, &StagedDesk::changed);
}

void StagedDesk::setPlans(RolloutPlans* plans)
{
    m_plans = plans;
    connect(plans, &RolloutPlans::changed, this, &StagedDesk::refresh);
    connect(plans, &RolloutPlans::saved, this, &StagedDesk::choose);
    refresh();
}

const RolloutView* StagedDesk::view() const
{
    return m_plans ? m_plans->view(m_chosen) : nullptr;
}

std::optional<Verdict> StagedDesk::verdict() const
{
    const RolloutView* rolloutView = view();
    return rolloutView ? rolloutView->verdict() : std::nullopt;
}

void StagedDesk::choose(const QString& id)
{
    m_chosen = id;
    refresh();
}

void StagedDesk::refresh()
{
    QList<QVariantMap> rows;

    for (const RolloutView& v : m_plans->views())
    {
        const auto now = v.verdict();
        rows << QVariantMap
        {
            {
                "key",
                q(v.plan.id)
            },
            {
                "text",
                q(v.plan.name)
            },
            {
                "line",
                now ? q(now->phaseText()) : tr("Can't be judged")
            },
            {
                "tone",
                int(toneOf(now))
            }
        };
    }

    m_list.put(rows);

    if (m_list.rowOf(m_chosen) < 0)
    {
        m_chosen = rows.isEmpty() ? QString() : rows.first().value(QStringLiteral("key")).toString();
    }

    putRings();
    emit changed();
}

void StagedDesk::putRings()
{
    const RolloutView* rolloutView = view();
    const auto now = verdict();
    QList<QVariantMap> rows;

    for (int i = 0; rolloutView && i < int(rolloutView->plan.rings.size()); ++i)
    {
        const rollout::Ring& ring = rolloutView->plan.rings[std::size_t(i)];
        const RingState state = now ? now->rings[std::size_t(i)] : RingState{};
        const bool open = now && i <= now->current, wasSigned = i < int(rolloutView->plan.approvedRings.size());
        const QString none = QStringLiteral("–");
        const auto count = [&](int n)
        {
            return open ? QString::number(n) : none;
        };

        const QString waiting = !state.waitingKnown
                                    ? (state.waiting ? tr("%1 or more").arg(state.waiting) : tr("Not known"))
                                : state.waitingEstimate ? tr("About %1").arg(state.waiting)
                                                        : QString::number(state.waiting);
        rows << QVariantMap
        {
            {
                "key",
                QString::number(i)
            },
            {
                "name",
                q(rolloutView->plan.ringName(i))
            },
            {
                "stands",
                now         ? q(state.stateText())
                : wasSigned ? tr("Approved")
                            : tr("Not approved")
            },
            {
                "tone",
                int(toneOf(state.state))
            },
            {
                "healthy",
                count(state.healthy)
            },
            {
                "failed",
                count(state.failed)
            },
            {
                "refused",
                count(state.refused)
            },
            {
                "waiting",
                open ? waiting : none
            },
            {
                "soak",
                state.state == RingState::State::Soaking ? tr("%1 left").arg(q(rollout::Judge::duration(state.left)))
                : ring.soakMinutes == 0
                    ? tr("Not watched")
                    : tr("Watched for %1").arg(q(rollout::Judge::duration(std::chrono::minutes(ring.soakMinutes))))
            },
            {
                "guard",
                tr("Stops above %1% failed, after %2 or more results")
                    .arg(ring.guard.maxFailurePercent)
                    .arg(ring.guard.minResults)
            }
        };
    }

    m_rings.put(rows);
}

QString StagedDesk::name() const
{
    return view() ? q(view()->plan.name) : QString();
}

QString StagedDesk::change() const
{
    return view() && view()->plan.name != view()->plan.change() ? q(view()->plan.change()) : QString();
}

QString StagedDesk::phase() const
{
    return !view() ? QString() : verdict() ? q(verdict()->phaseText()) : tr("Can't judge this rollout");
}

int StagedDesk::tone() const
{
    return int(toneOf(verdict()));
}

QString StagedDesk::reason() const
{
    return !view() ? QString() : verdict() ? q(verdict()->reason) : view()->problem;
}

bool StagedDesk::halted() const
{
    const auto currentVerdict = verdict();
    return currentVerdict && currentVerdict->phase == Phase::Halted;
}

QStringList StagedDesk::notes() const
{
    const RolloutView* rolloutView = view();
    const auto now = verdict();

    if (!rolloutView || !now)
    {
        return {};
    }

    QStringList out;

    if (halted())
    {
        out << q(rollout::Judge::haltNote(rolloutView->plan));
    }

    if (const int n = rolloutView->seen->already)
    {
        out << (n == 1 ? tr("1 machine already had this version and is not counted.")
                       : tr("%1 machines already had this version and are not counted.").arg(n));
    }

    if (rolloutView->plan.version && now->phase == Phase::Waiting && !m_plans->publishes())
    {
        out << tr("Machines see a ring once you publish the approved policy file: %1")
                   .arg(q(rolloutView->plan.version->policyFile));
    }

    return out;
}

QString StagedDesk::refused() const
{
    return !m_plans || m_plans->refused().isEmpty() ? QString()
                                                    : tr("Not shown, because the file can't be trusted: %1")
                                                          .arg(m_plans->refused().join(QStringLiteral("; ")));
}

QString StagedDesk::whyNot() const
{
    return m_core->session()->gate()->may("operator") ? QString() : m_core->session()->gate()->why("operator");
}

bool StagedDesk::overrides() const
{
    const auto currentVerdict = verdict();
    return currentVerdict && !currentVerdict->canApprove() && currentVerdict->canOverride();
}

QString StagedDesk::approve() const
{
    const auto currentVerdict = verdict();
    return !currentVerdict || currentVerdict->next < 0
               ? QString()
               : (overrides() ? tr("Override and approve ring %1…") : tr("Approve ring %1…"))
                     .arg(currentVerdict->next + 1);
}

QString StagedDesk::whyNotApprove() const
{
    const auto currentVerdict = verdict();
    return !whyNot().isEmpty()                                               ? whyNot()
           : currentVerdict && (currentVerdict->canApprove() || overrides()) ? QString()
                                                                             : reason();
}

bool StagedDesk::mayEdit() const
{
    return view() && !view()->plan.started();
}

bool StagedDesk::mayPublish() const
{
    return view() && m_plans->publishes() && view()->plan.version && view()->plan.started();
}

QString StagedDesk::recall() const
{
    return halted() && view()->plan.version ? tr("Recall %1…").arg(q(view()->plan.version->version)) : QString();
}

QString StagedDesk::rollBack() const
{
    return halted() && view()->plan.version ? tr("Roll back %1…").arg(q(view()->plan.version->product)) : QString();
}

void StagedDesk::withRole(void (RolloutPlans::*what)(const QString&))
{
    if (view() && m_core->operatorOrSay())
    {
        (m_plans->*what)(m_chosen);
    }
}

void StagedDesk::create()
{
    if (m_plans && m_core->operatorOrSay())
    {
        m_plans->askCreate();
    }
}

void StagedDesk::askToApprove()
{
    withRole(&RolloutPlans::askApprove);
}

void StagedDesk::edit()
{
    withRole(&RolloutPlans::askEdit);
}

void StagedDesk::remove()
{
    withRole(&RolloutPlans::askDelete);
}

void StagedDesk::publishAgain()
{
    withRole(&RolloutPlans::publishAgain);
}

void StagedDesk::askToRecall()
{
    withRole(&RolloutPlans::askRecall);
}

void StagedDesk::showResults()
{
    if (view())
    {
        m_core->resultsDesk()->openRollout(m_chosen);
    }
}

PushTarget StagedDesk::received(const rollout::Plan& p, const rollout::Inventory& inv)
{
    PushTarget target;

    if (!p.version)
    {
        return target;
    }

    for (const auto& m : inv.machines)
    {
        if (const auto it = m.products.find(p.version->product);
            it != m.products.end() && it->second.installed == p.version->version)
        {
            target.machines.push_back(m.id);
        }
    }

    const int newest = int(p.approvedRings.size()) - 1;
    if (target.machines.empty() && p.percentThrough(newest) == 0)
    {
        target.groups = p.groupsThrough(newest);
    }

    return target;
}

void StagedDesk::askToRollBack()
{
    const RolloutView* rolloutView = view();

    if (!rolloutView || !rolloutView->plan.version)
    {
        return;
    }

    const PushTarget target = received(rolloutView->plan, m_plans->inventory());
    m_core->openPush(fleet::CommandAction::Rollback, q(rolloutView->plan.version->product), {}, nullptr, {}, &target);
}

} // namespace updraft::fleet_ui
