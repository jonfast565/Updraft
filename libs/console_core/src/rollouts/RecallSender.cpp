#include "RecallSender.h"

#include "updraft/base/Text.h"
#include "updraft/base/Time.h"
#include "updraft/keys/ApprovalKey.h"
#include "updraft/publish/RingApproval.h"
#include "updraft/publish/WayBack.h"

#include <optional>
#include <utility>

namespace updraft::fleet_ui
{

using publish::PolicyFile;
using publish::RingApproval;
using rollout::Plan;
using ui_style::Tone;

namespace
{

const char* const kOtherVersions =
    "Nothing was recalled: the policy has changed, and machines would go back to another version. Review it again.";

}

void RecallSender::recall(const QString& id, const keys::KeyRef& which, const std::vector<std::string>& back)
{
    const RolloutView* rolloutView = view(id);

    if (!rolloutView || !rolloutView->plan.version || m_host.busy(id))
    {
        return;
    }

    if (!publishes(rolloutView->plan))
    {
        return here(id, which, back);
    }

    m_host.begin(id);

    auto why = [this, self = m_host.guard(), id, which, back](const QString& problem)
    {
        if (!self)
        {
            return;
        }

        if (!problem.isEmpty())
        {
            return finish(id, QStringLiteral("Nothing was recalled. %1").arg(problem), Tone::Danger);
        }

        if (m_host.publishing()->byServer())
        {
            return byTheServer(id, which, back);
        }

        m_host.release(id);
        here(id, which, back);
    };

    m_host.publishing()->prepare(q(rolloutView->plan.version->policyFile), std::move(why));
}

// The server approves the recall. That machines which have the version leave it needs the person's word beside it.
void RecallSender::byTheServer(const QString& id, const keys::KeyRef& which, const std::vector<std::string>& back)
{
    std::string why;
    const auto plan = m_host.store().load(id.toStdString(), &why);
    const auto policy = plan && plan->version ? PolicyFile::read(plan->version->policyFile, &why) : std::nullopt;

    if (!policy)
    {
        return finish(id, QStringLiteral("Nothing was recalled: %1").arg(q(why)), Tone::Danger);
    }

    if (wayBack(*policy, *plan) != back)
    {
        return finish(id, QString::fromLatin1(kOtherVersions), Tone::Danger);
    }

    publish::PolicyChanges changes = RingApproval::recallOf(*policy, *plan);
    const QString what = QStringLiteral("%1 %2").arg(q(plan->version->product), q(plan->version->version));
    QString stay;

    if (!which.none() && !back.empty())
    {
        const auto key = keys::ApprovalKey::load(which);

        why = key.ok() ? publish::WayBack::allow(plan->version->product, plan->version->version, back, key.key,
                                                 m_host.trust(), base::Time::now(), &changes)
                       : key.error;

        if (!why.empty())
        {
            stay = q(why);
        }
    }

    const bool leave = !which.none() && stay.isEmpty() && !back.empty();

    if (changes.empty())
    {
        return finish(id,
                      QStringLiteral("%1 is recalled already. %2")
                          .arg(what, stay.isEmpty()
                                         ? QStringLiteral("To let machines go back, choose your approval key.")
                                         : stay),
                      Tone::Warning);
    }

    auto onRecalled = [this, id, plan = *plan, what, leave, stay](const PolicyFile&, const QString& warnings) mutable
    {
        plan.note(base::Time::now(),
                  "Recalled " + plan.version->product + " " + plan.version->version + " in the policy.");
        m_host.store().save(&plan);

        const QString text =
            leave
                ? QStringLiteral("%1 is recalled and published. Machines on it go back at their next check.").arg(what)
                : QStringLiteral(
                      "%1 is recalled and published. Machines on it keep it until a person approves that they may go back.%2")
                      .arg(what, stay.isEmpty() ? QString() : QStringLiteral(" (%1)").arg(stay));

        finish(id, text + (warnings.isEmpty() ? QString() : QStringLiteral(" (%1)").arg(warnings)),
               leave ? Tone::Success : Tone::Warning);
    };

    m_release.askServer(id, plan->version->policyFile, *policy, changes, std::move(onRecalled));
}

void RecallSender::here(const QString& id, const keys::KeyRef& which, const std::vector<std::string>& back)
{
    const RolloutView* rolloutView = view(id);

    if (!rolloutView || !rolloutView->plan.version)
    {
        return;
    }

    Plan plan = rolloutView->plan;
    const rollout::VersionChange change = *plan.version;
    const base::TimePoint now = rolloutView->seen ? rolloutView->seen->now : base::Time::now();
    std::string why;
    std::vector<std::string> warnings;
    const auto key = keys::ApprovalKey::load(which);

    if (!key.ok())
    {
        notice(q(key.error), Tone::Danger);
        return;
    }

    const auto policy = PolicyFile::read(change.policyFile, &why);

    if (policy && wayBack(*policy, plan) != back)
    {
        notice(QString::fromLatin1(kOtherVersions), Tone::Danger);
        return;
    }

    const auto recalled =
        policy ? RingApproval::recall(*policy, plan, key.key, m_host.trust(), &why, &warnings) : std::nullopt;

    if (!recalled || !recalled->write(change.policyFile, &why))
    {
        notice(QStringLiteral("Nothing was recalled: %1").arg(q(why)), Tone::Danger);
        return;
    }

    plan.note(now, "Recalled " + change.product + " " + change.version + " in the policy.");
    m_host.store().save(&plan);

    if (publishes(plan))
    {
        return m_release.publish(
            id, *recalled, QStringLiteral("The recall of %1 %2 is approved").arg(q(change.product), q(change.version)));
    }

    notice(
        QStringLiteral(
            "%1 %2 is recalled in %3. Publish that file and its .sig; machines on it then go back at their next check. (%4)")
            .arg(q(change.product), q(change.version), q(change.policyFile), q(base::Text::join(warnings, "; "))),
        Tone::Success);
    m_host.refresh();
}

} // namespace updraft::fleet_ui
