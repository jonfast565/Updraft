#include "PolicyRelease.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Time.h"
#include "updraft/publish/PolicyPublisher.h"
#include "updraft/publish/RingApproval.h"
#include "updraft/rollout/Judge.h"

#include <QByteArray>
#include <QJsonArray>
#include <QJsonObject>
#include <QStringList>

#include <utility>

namespace updraft::fleet_ui
{

using publish::PolicyFile;
using ui_style::Tone;

// `before` is what it was made for: if somebody else was first, the server refuses. An answer that got lost costs
// nothing: the policy there is then a newer one, which this copy takes over before the ring is looked at again.
void PolicyRelease::askServer(const QString& id, const std::string& file, const PolicyFile& before,
                              const publish::PolicyChanges& changes, Changed then)
{
    const base::Json body =
        base::Json().set("base", base::Crypto::sha256Hex(before.json)).set("changes", changes.toJson());

    auto done = [this, self = m_host.guard(), id, file, then = std::move(then)](int status, const QJsonObject& answer)
    {
        if (!self)
        {
            return;
        }

        if (status == 0)
        {
            return finish(id, QStringLiteral("The fleet server didn't answer. Check the result before you retry."),
                          Tone::Danger);
        }

        if (status != 200)
        {
            return finish(
                id, QStringLiteral("The fleet server did not approve it: %1").arg(answer.value(u"message").toString()),
                Tone::Danger);
        }

        const PolicyFile now
        {
            answer.value(u"file").toString().toStdString(), answer.value(u"signature").toString().toStdString()
        };

        std::string why =
            m_host.trust().vouched(DocumentKind::Policy, Right::kPolicy, now.json, now.signature, base::Time::now());

        if (!why.empty())
        {
            return finish(id,
                          QStringLiteral("The fleet server published a policy that machines refuse: %1.").arg(q(why)),
                          Tone::Danger);
        }

        if (!now.write(file, &why))
        {
            return finish(id, QStringLiteral("It is published, but your copy could not be written: %1.").arg(q(why)),
                          Tone::Danger);
        }

        QStringList warnings;

        for (const QJsonValue& w : answer.value(u"warnings").toArray())
        {
            warnings << w.toString();
        }

        then(now, warnings.join(QStringLiteral("; ")));
    };

    m_host.client()->request("POST", QStringLiteral("/admin/policy"), QByteArray::fromStdString(body.dump()),
                             std::move(done));
}

void PolicyRelease::publish(const QString& id, const PolicyFile& policy, const QString& signedText)
{
    m_host.begin(id);

    const auto onPublished = [this, self = m_host.guard(), id, policy, signedText,
                              to = m_host.publishing()->name()](const Publishing::Outcome& out)
    {
        if (!self)
        {
            return;
        }

        const QString done = signedText.isEmpty() ? QStringLiteral("The policy is published")
                                                  : signedText + QStringLiteral(" and published");
        if (out.why.empty())
        {
            return finish(id, QStringLiteral("%1 to %2.").arg(done, to), Tone::Success);
        }

        if (out.taken)
        {
            return finish(id, overtaken(id, policy, out.there), Tone::Danger);
        }

        finish(id,
               (signedText.isEmpty() ? QStringLiteral("Not published: %1")
                                     : signedText + QStringLiteral(", but not published: %1 Then use Publish again."))
                   .arg(q(out.why)),
               Tone::Danger);
    };

    m_host.publishing()->publish(policy, m_host.trust(), onPublished);
}

// Somebody else published first, so this policy never will be. The file becomes theirs, and a ring that no machine will
// see is taken back, so that it can be approved again.
QString PolicyRelease::overtaken(const QString& id, const PolicyFile& ours, const PolicyFile& theirs)
{
    if (!m_host.trust()
             .vouched(DocumentKind::Policy, Right::kPolicy, theirs.json, theirs.signature, base::Time::now())
             .empty())
    {
        return QStringLiteral("Not published: another policy is there, and nobody of your fleet approved it.");
    }

    std::string why;
    auto plan = m_host.store().load(id.toStdString(), &why);

    if (!plan || !plan->version || !theirs.write(plan->version->policyFile, &why))
    {
        return QStringLiteral(
                   "Not published: somebody else published first, and your copy could not be brought up to date: %1.")
            .arg(q(why));
    }

    if (publish::RingApproval::carries(theirs, *plan))
    {
        return QStringLiteral("Somebody else published a newer policy, and this ring is in it.");
    }

    if (!rollout::Judge::forgetRing(&*plan, publish::PolicyPublisher::serial(ours), base::Time::now()))
    {
        return QStringLiteral(
            "Not published: somebody else changed the policy first. Your copy is up to date again: do this once more.");
    }

    if (!m_host.store().save(&*plan, &why))
    {
        return QStringLiteral("Not published, and the plan could not be saved: %1.").arg(q(why));
    }

    return QStringLiteral(
        "Not published: somebody else changed the policy first. This ring is open again. Review it and approve again.");
}

void PolicyRelease::publishAgain(const QString& id)
{
    const RolloutView* rolloutView = view(id);

    if (!rolloutView || !publishes(rolloutView->plan) || m_host.busy(id))
    {
        return;
    }

    std::string why;
    const auto policy = PolicyFile::read(rolloutView->plan.version->policyFile, &why);

    if (!policy)
    {
        notice(QStringLiteral("Not published: %1.").arg(q(why)), Tone::Danger);
        return;
    }

    if (why = m_host.trust().vouched(DocumentKind::Policy, Right::kPolicy, policy->json, policy->signature,
                                     base::Time::now());
        !why.empty())
    {
        notice(QStringLiteral("Not published: %1.").arg(q(why)), Tone::Warning);
        return;
    }

    publish(id, *policy, {});
}

} // namespace updraft::fleet_ui
