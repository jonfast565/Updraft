#include "RolloutQuestions.h"

#include "updraft/base/Fs.h"
#include "updraft/base/Time.h"
#include "updraft/model/StepBack.h"
#include "updraft/publish/RingApproval.h"
#include "updraft/publish/WayBack.h"
#include "updraft/rollout/Judge.h"
#include "updraft/rollout/PlanCodec.h"

#include <QStringList>

#include <algorithm>
#include <cstddef>
#include <filesystem>
#include <optional>
#include <system_error>
#include <utility>

namespace updraft::fleet_ui
{

using publish::PolicyFile;
using publish::RingApproval;
using rollout::Judge;
using rollout::Plan;
using rollout::Verdict;
using ui_style::Tone;

Plan RolloutQuestions::fresh() const
{
    Plan plan;
    plan.id = Plan::newId();
    plan.created = base::Time::now();
    plan.server = Plan::canonicalServer(m_host.client()->server().toString().toStdString());

    for (const char* r : { "5%", "25%", "everyone" })
    {
        plan.rings.push_back(*rollout::PlanCodec::ringFromText(r));
    }

    for (const auto& e : m_host.store().list())
    {
        if (!e.plan || !e.plan->version || e.plan->server != plan.server)
        {
            continue;
        }

        std::error_code gone;

        plan.rings = e.plan->rings;

        plan.version =
            rollout::VersionChange
        {
            {},
            {},
            e.plan->version->channel,
            std::filesystem::is_regular_file(base::Fs::path(e.plan->version->policyFile), gone)
                ? e.plan->version->policyFile
                : std::string()
        };

        break;
    }

    std::error_code gone;
    const std::string published =
        m_host.publishing() ? m_host.publishing()->workingCopy().toStdString() : std::string();

    if (published.empty() || !std::filesystem::is_regular_file(base::Fs::path(published), gone))
    {
        return plan;
    }

    if (!plan.version)
    {
        plan.version = rollout::VersionChange
        {
            {},
            {},
            "stable",
            {}
        };
    }

    plan.version->policyFile = published;
    return plan;
}

// A rollout planned over an old copy would only be refused when its first ring is approved.
void RolloutQuestions::withCurrentPolicy(std::function<void()> then)
{
    if (!m_host.publishing() || !m_host.publishing()->on())
    {
        return then();
    }

    auto file = [this, self = m_host.guard(), then = std::move(then)](const QString& why)
    {
        if (!self)
        {
            return;
        }

        if (!why.isEmpty())
        {
            notice(why, Tone::Warning);
        }

        then();
    };

    m_host.publishing()->bringUpToDate(std::move(file));
}

void RolloutQuestions::createFor(const QString& product, const QString& version)
{
    auto now = [this, product, version]
    {
        Plan plan = fresh();

        if (!plan.version)
        {
            plan.version = rollout::VersionChange
            {
                {},
                {},
                "stable",
                {}
            };
        }

        plan.version->product = product.toStdString();
        plan.version->version = version.toStdString();
        createFrom(plan);
    };

    withCurrentPolicy(std::move(now));
}

void RolloutQuestions::create()
{
    if (!m_host.client()->configured())
    {
        notice(QStringLiteral("Connect to a fleet server first: a rollout is judged by its reports."), Tone::Danger);
        return;
    }

    const auto now = [this]
    {
        createFrom(fresh());
    };

    withCurrentPolicy(now);
}

void RolloutQuestions::createFrom(const Plan& draft, std::function<void()> saved)
{
    if (!m_host.client()->configured())
    {
        notice(QStringLiteral("Connect to a fleet server first: a rollout is judged by its reports."), Tone::Danger);
        return;
    }

    if (!m_host.ask().plan)
    {
        return;
    }

    auto product = [this, self = m_host.guard(), saved = std::move(saved)](const Plan& p)
    {
        if (self && m_host.save(p) && saved)
        {
            saved();
        }
    };

    m_host.ask().plan(m_host.inventory(), draft, std::move(product));
}

void RolloutQuestions::edit(const QString& id)
{
    const RolloutView* rolloutView = view(id);

    if (!rolloutView || rolloutView->plan.started() || !m_host.ask().plan)
    {
        return;
    }

    auto product = [this, self = m_host.guard()](const Plan& p)
    {
        if (self)
        {
            m_host.save(p);
        }
    };

    m_host.ask().plan(m_host.inventory(), rolloutView->plan, std::move(product));
}

void RolloutQuestions::remove(const QString& id)
{
    const RolloutView* rolloutView = view(id);

    if (!rolloutView || !m_host.ask().sure)
    {
        return;
    }

    auto path = [this, self = m_host.guard(), id]
    {
        if (self)
        {
            m_host.remove(id);
        }
    };

    m_host.ask().sure(
        {
            QStringLiteral("Delete rollout"),
            QStringLiteral(
                "Delete the rollout “%1” and its record? Rings that were approved stay approved; no machine changes.")
                .arg(q(rolloutView->plan.name)),
            QStringLiteral("Delete")
        },
        std::move(path));
}

QString RolloutQuestions::whom(const std::vector<std::string>& ids) const
{
    constexpr std::size_t kNamed = 8;
    QStringList names;

    for (std::size_t i = 0; i < std::min(ids.size(), kNamed); ++i)
    {
        names << (m_host.names().of ? m_host.names().of(ids[i]) : q(ids[i]).left(12));
    }

    if (ids.size() > kNamed)
    {
        names << QStringLiteral("and %1 more").arg(ids.size() - kNamed);
    }

    return names.join(QStringLiteral(", "));
}

void RolloutQuestions::approve(const QString& id)
{
    const RolloutView* rolloutView = view(id);

    if (!rolloutView || !rolloutView->seen || !m_host.ask().approve)
    {
        return;
    }

    const Verdict verdict = Judge::evaluate(rolloutView->plan, *rolloutView->seen);
    std::string why;
    const auto policy =
        rolloutView->plan.version ? PolicyFile::read(rolloutView->plan.version->policyFile, &why) : std::nullopt;
    const publish::RingProposal proposal =
        RingApproval::propose(rolloutView->plan, *rolloutView->seen, m_host.inventory(), policy);

    if (!proposal.problem.empty())
    {
        notice(q(why.empty() ? proposal.problem : why), Tone::Danger);
        return;
    }

    const bool over = !verdict.canApprove();

    ApprovalQuestion ask
    {
        q(rolloutView->plan.ringName(verdict.next)),
        q(proposal.summary),
        {},
        over ? QStringLiteral("Override and approve") : QStringLiteral("Approve this ring"),
        false,
        over,
        byServer(rolloutView->plan)
    };

    if (over)
    {
        ask.warning =
            QStringLiteral(
                "%1 This overrides the plan. Failures so far are accepted; any new one halts the rollout again.")
                .arg(q(verdict.reason));
    }

    if (!proposal.machines.empty())
    {
        ask.summary += u'\n' + whom(proposal.machines);
    }

    if (const QString doubt = m_host.names().doubts ? m_host.names().doubts(proposal.machines) : QString();
        !doubt.isEmpty())
    {
        ask.warning += (ask.warning.isEmpty() ? QString() : QStringLiteral("\n")) + doubt;
    }

    for (const std::string& w : proposal.warnings)
    {
        ask.warning += (ask.warning.isEmpty() ? QString() : QStringLiteral("\n")) + q(w);
    }

    auto version = [this, self = m_host.guard(), id, phase = verdict.phaseName(), failures = verdict.failures(),
                    machines = proposal.machines](const ApprovalQuestion::Approved& s)
    {
        if (self)
        {
            m_host.approveRing(id, { s.key, s.reason, phase, failures, machines });
        }
    };

    m_host.ask().approve(ask, std::move(version));
}

// The person approves for the versions shown here, so they come from the newest policy there is.
void RolloutQuestions::recall(const QString& id)
{
    const RolloutView* rolloutView = view(id);

    if (!rolloutView || !rolloutView->plan.version || !m_host.ask().approve)
    {
        return;
    }

    if (!publishes(rolloutView->plan))
    {
        return recallOf(*rolloutView);
    }

    auto askRecall = [this, id]
    {
        if (const RolloutView* now = view(id))
        {
            recallOf(*now);
        }
    };

    withCurrentPolicy(std::move(askRecall));
}

void RolloutQuestions::recallOf(const RolloutView& v)
{
    const rollout::VersionChange change = *v.plan.version;
    const QString id = q(v.plan.id);
    std::string why;
    const auto policy = PolicyFile::read(change.policyFile, &why);

    if (!policy)
    {
        notice(QStringLiteral("Nothing was recalled: %1").arg(q(why)), Tone::Danger);
        return;
    }

    const std::vector<std::string> back = wayBack(*policy, v.plan);
    const QString older = q(
        publish::WayBack::said(policy->json, RingApproval::recallOf(*policy, v.plan), change.product, change.version));
    const bool done = !policy->json.empty() &&
                      RingApproval::recallOf(*policy, v.plan).empty(); // what is left is to let machines go back

    if (done && back.empty())
    {
        notice(QStringLiteral("%1 %2 is recalled already.").arg(q(change.product), q(change.version)), Tone::Neutral);
        return;
    }

    ApprovalQuestion ask
    {
        done ? QStringLiteral("Let machines go back") : QStringLiteral("Recall version"),
        recallSummary(v.plan, older, done, !back.empty()),
        {},
        done ? QStringLiteral("Approve") : QStringLiteral("Approve the recall")
    };

    if (byServer(v.plan) && !done)
    {
        ask.withoutKey = QStringLiteral("Without your key, machines that have %1 keep it.").arg(q(change.version));
    }

    if (byServer(v.plan) && back.empty())
    {
        ask.byServer = true; // nobody goes back, so there is nothing for a person to allow
    }

    auto version = [this, self = m_host.guard(), id, back](const ApprovalQuestion::Approved& s)
    {
        if (self)
        {
            m_host.recall(id, s.key, back);
        }
    };

    m_host.ask().approve(ask, std::move(version));
}

QString RolloutQuestions::recallSummary(const Plan& plan, const QString& older, bool done, bool goesBack) const
{
    const rollout::VersionChange& change = *plan.version;

    return done
               ? QStringLiteral(
                     "%1 %2 is recalled already. Machines on it or an older version may go back to %3, for %4 days.")
                     .arg(q(change.product), q(change.version), older)
                     .arg(StepBack::kMaxDays)
               : QStringLiteral("Recalls %1 %2 in %3. %4 machines on it%6 go back to %5, and this rollout can't go on.")
                     .arg(q(change.product), q(change.version), q(change.policyFile),
                          publishes(plan) ? QStringLiteral("It is published at once:")
                                          : QStringLiteral("Once you publish the file,"),
                          goesBack ? older : QStringLiteral("the version before"),
                          goesBack ? QStringLiteral(" or an older version may, for %1 days,").arg(StepBack::kMaxDays)
                                   : QString());
}

} // namespace updraft::fleet_ui
