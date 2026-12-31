#include "RingSender.h"

#include "updraft/base/Json.h"
#include "updraft/base/Time.h"
#include "updraft/fleet/BuiltCommand.h"
#include "updraft/fleet/CommandBuilder.h"
#include "updraft/fleet/CommandVerifier.h"
#include "updraft/keys/ApprovalKey.h"
#include "updraft/keys/KnownFleet.h"
#include "updraft/publish/RingApproval.h"
#include "updraft/qt_convert/QtJson.h"
#include "updraft/rollout/Evidence.h"
#include "updraft/rollout/Judge.h"

#include <QByteArray>
#include <QJsonObject>

#include <optional>
#include <utility>

namespace updraft::fleet_ui
{

using publish::PolicyFile;
using publish::RingApproval;
using rollout::Judge;
using rollout::Observation;
using rollout::Plan;
using rollout::Verdict;
using ui_style::Tone;

void RingSender::approve(const QString& id, const RolloutPlans::Decision& d)
{
    if (m_host.busy(id))
    {
        return;
    }

    std::string why;
    const auto plan = m_host.store().load(id.toStdString(), &why);

    if (!plan)
    {
        notice(QStringLiteral("Couldn't read the rollout: %1.").arg(q(why)), Tone::Danger);
        return;
    }

    m_host.begin(id);

    if (!publishes(*plan))
    {
        return look(*plan, d);
    }

    const auto onPrepared = [this, self = m_host.guard(), plan = *plan, d](const QString& problem)
    {
        if (!self)
        {
            return;
        }

        if (!problem.isEmpty())
        {
            return finish(q(plan.id), QStringLiteral("Nothing was approved. %1").arg(problem), Tone::Danger);
        }

        look(plan, d);
    };

    m_host.publishing()->prepare(q(plan->version->policyFile), onPrepared);
}

void RingSender::look(const Plan& plan, const RolloutPlans::Decision& d)
{
    auto then = [this, plan, d](const Observation& o, const rollout::Inventory& inv)
    {
        const QPointer<QObject> self = m_host.guard();

        auto done = [this, self, plan, d, o, inv](int status, const QJsonObject& body)
        {
            if (!self)
            {
                return;
            }

            if (status != 200)
            {
                return finish(q(plan.id), QStringLiteral("The fleet server didn't answer, so nothing was approved."),
                              Tone::Danger);
            }

            approveSeen(plan, d, o, inv, QtJson::fromQt(body)["commands"]);
        };

        m_host.client()->request("GET", QStringLiteral("/admin/commands"), {}, std::move(done));
    };

    lookAgain(plan, std::move(then));
}

// The state is fetched again for the signature: the page may be a poll behind, and a failure in between must count.
void RingSender::lookAgain(const Plan& p, Seen then)
{
    const QPointer<QObject> self = m_host.guard();
    const QString id = q(p.id);

    const auto failed = [this, self, id]
    {
        if (self)
        {
            finish(id, QStringLiteral("The fleet server didn't answer, so nothing was approved."), Tone::Danger);
        }
    };

    auto done = [this, self, p, then, failed](int status, const QJsonObject& machines)
    {
        if (!self || status != 200)
        {
            return failed();
        }

        const auto inv = rollout::Inventory::fromJson(QtJson::fromQt(machines)["machines"]);

        auto onEvidence = [self, p, inv, then, failed](int code, const QJsonObject& body)
        {
            const auto seen =
                self && code == 200 ? rollout::Evidence::read(p, QtJson::fromQt(body), inv) : std::nullopt;

            if (!seen)
            {
                return failed();
            }

            then(*seen, inv);
        };

        m_host.client()->request("GET", q(rollout::Evidence::path(p)), {}, std::move(onEvidence));
    };

    m_host.client()->request("GET", QStringLiteral("/admin/machines"), {}, std::move(done));
}

void RingSender::approveSeen(Plan plan, const RolloutPlans::Decision& decision, const Observation& observation,
                             const rollout::Inventory& inventory, const base::Json& commands)
{
    const QString id = q(plan.id);
    std::string why;
    const Verdict now = Judge::evaluate(plan, observation);

    if (Judge::record(&plan, observation) && !m_host.store().save(&plan, &why))
    {
        return finish(id, QStringLiteral("Nothing was approved: %1.").arg(q(why)), Tone::Danger);
    }

    if (now.newHalt)
    {
        m_host.announce(plan, now);
    }

    if (now.phaseName() != decision.phase || now.failures() != decision.failures)
    {
        return finish(id, QStringLiteral("Nothing was approved because the rollout has changed. %1").arg(q(now.reason)),
                      Tone::Danger);
    }

    std::optional<PolicyFile> policy;

    if (plan.version && !(policy = PolicyFile::read(plan.version->policyFile, &why)))
    {
        return finish(id, QStringLiteral("Nothing was approved: %1.").arg(q(why)), Tone::Danger);
    }

    const bool server = byServer(plan);
    const auto key = server ? keys::ApprovalKey() : keys::ApprovalKey::load(decision.key);

    if (!server && !key.ok())
    {
        return finish(id, q(key.error), Tone::Danger);
    }

    const auto me = server ? std::nullopt : keys::KnownFleet::shared().holder(keys::ApprovalKey::publicKeyOf(key.key));
    const std::int64_t lastSerial = fleet::CommandBuilder::highestSerial(
        commands, me ? me->id : std::string(), fleet::CommandVerifier::highestAllowedSerial(base::Time::now()));

    const auto seal = [this, &decision](fleet::Command command)
    {
        return m_host.scripts() ? m_host.scripts()->seal(command, decision.key, {})
                                : fleet::BuiltCommand{ std::nullopt, "This console can't encrypt scripts." };
    };

    publish::RingResult result =
        RingApproval::approve(plan, observation, inventory, policy,
                              {
                                  key.key, decision.reason.toStdString(), lastSerial, base::Time::now(), m_host.trust(),
                                  server, decision.machines, seal
                              });

    if (!result.ok())
    {
        return finish(id, QStringLiteral("Nothing was approved. %1").arg(q(result.error)), Tone::Danger);
    }

    if (server)
    {
        return publishByServer(id, plan.version->policyFile, *policy, result);
    }

    completeHere(id, plan, std::move(result));
}

void RingSender::publishByServer(const QString& id, const std::string& file, const PolicyFile& before,
                                 const publish::RingResult& result)
{
    auto then = [this, id, result = result](const PolicyFile& approved, const QString&) mutable
    {
        RingApproval::completed(&result, approved);

        std::string why;
        const QString name = q(result.plan.ringName(int(result.plan.approvedRings.size()) - 1));

        if (!m_host.store().save(&result.plan, &why))
        {
            return finish(id, QStringLiteral("%1 is published, but the plan could not be saved: %2.").arg(name, q(why)),
                          Tone::Danger);
        }

        finish(id,
               QStringLiteral("%1 is approved by the fleet server and published (serial %2).")
                   .arg(name)
                   .arg(result.plan.approvedRings.back().policySerial),
               Tone::Success);
    };

    m_release.askServer(id, file, before, *result.changes, std::move(then));
}

// Approved with a key of this computer: the policy and the plan are written, then published or sent.
void RingSender::completeHere(const QString& id, const Plan& plan, publish::RingResult result)
{
    std::string why;

    if (result.policy && !result.policy->write(plan.version->policyFile, &why))
    {
        return finish(id, QStringLiteral("Couldn't write the policy file: %1.").arg(q(why)), Tone::Danger);
    }

    if (!m_host.store().save(&result.plan, &why))
    {
        return finish(id, QStringLiteral("The ring was approved, but the plan could not be saved: %1.").arg(q(why)),
                      Tone::Danger);
    }

    const QString ring = q(result.plan.ringName(int(result.plan.approvedRings.size()) - 1));

    if (result.policy && publishes(plan))
    {
        return m_release.publish(
            id, *result.policy,
            QStringLiteral("%1 is approved (serial %2)").arg(ring).arg(result.plan.approvedRings.back().policySerial));
    }

    if (result.policy)
    {
        return finish(
            id,
            QStringLiteral("%1 is approved, in %2 (serial %3). Publish that file and its .sig so your machines see it.")
                .arg(ring, q(plan.version->policyFile))
                .arg(result.plan.approvedRings.back().policySerial),
            Tone::Success);
    }

    sendNext(std::move(result.plan), std::move(result.envelopes), 0, {}, {});
}

// One command after the other. The plan already lists them all; one the server refuses is taken out again, and one
// without an answer stays until a later poll finds out whether it arrived.
void RingSender::sendNext(Plan plan, std::vector<std::string> envelopes, std::size_t at, std::vector<std::string> lost,
                          QString problem)
{
    if (at < envelopes.size())
    {
        const QPointer<QObject> self = m_host.guard();
        const QByteArray body = QByteArray::fromStdString(envelopes[at]);

        auto done = [this, self, plan, envelopes, at, lost, problem](int status, const QJsonObject& reply) mutable
        {
            if (!self)
            {
                return;
            }

            const std::string command = plan.approvedRings.back().sends[at].command;
            if (status == 200)
            {
                plan.confirm(command);
            }
            else if (status != 0)
            {
                lost.push_back(command);
            }

            if (status != 200)
            {
                problem =
                    status == 0 ? QStringLiteral("the fleet server didn't answer") : reply.value(u"message").toString();
            }

            sendNext(std::move(plan), std::move(envelopes), at + 1, std::move(lost), problem);
        };

        m_host.client()->request("POST", QStringLiteral("/admin/commands"), body, std::move(done));
        return;
    }

    const QString id = q(plan.id);
    const QString ring = q(plan.ringName(int(plan.approvedRings.size()) - 1));

    Judge::forgetSends(&plan, lost, plan.approvedRings.back().at);

    std::string why;
    if (!m_host.store().save(&plan, &why))
    {
        return finish(id, QStringLiteral("The commands were sent, but the plan could not be saved: %1.").arg(q(why)),
                      Tone::Danger);
    }

    if (!problem.isEmpty())
    {
        return finish(id, QStringLiteral("%1 was not sent completely: %2.").arg(ring, problem), Tone::Danger);
    }

    finish(id,
           envelopes.empty()
               ? QStringLiteral("%1 adds no machines, so nothing was sent.").arg(ring)
               : QStringLiteral("%1 is approved and sent. Machines pick it up at their next report.").arg(ring),
           Tone::Success);
}

} // namespace updraft::fleet_ui
