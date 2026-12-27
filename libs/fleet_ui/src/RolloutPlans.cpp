#include "updraft/fleet_ui/RolloutPlans.h"
#include "updraft/fleet_ui/FleetEvents.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/keys/KeyRing.h"
#include "updraft/base/Text.h"
#include "updraft/fleet/CommandBuilder.h"
#include "updraft/fleet/CommandSigner.h"
#include "updraft/keys/KnownFleet.h"
#include "updraft/keys/ApprovalKey.h"
#include "updraft/publish/WayBack.h"
#include "updraft/qt_convert/QtJson.h"

#include <QPointer>

#include <filesystem>

namespace updraft::fleet_ui
{

using publish::PolicyFile;
using publish::RingApproval;
using rollout::Judge;
using rollout::Observation;
using rollout::Plan;
using rollout::Verdict;
using ui_style::Tone;

namespace
{

QString q(const std::string& s)
{
    return QString::fromStdString(s);
}

}

RolloutPlans::RolloutPlans(QtFleetClient* client, const QString& dir, QObject* parent)
    : QObject(parent),
      m_client(client),
      m_store(dir.toStdString())
{
    connect(m_client, &QtFleetClient::machinesChanged, this, &RolloutPlans::refresh);
    connect(m_client, &QtFleetClient::connectionChanged, this,
            [this](bool ok)
            {
                if (!ok)
                {
                    refresh();
                }
            });
    refresh();
}

const RolloutView* RolloutPlans::view(const QString& id) const
{
    for (const RolloutView& v : m_views)
    {
        if (q(v.plan.id) == id)
        {
            return &v;
        }
    }

    return nullptr;
}

rollout::Inventory RolloutPlans::inventory() const
{
    return rollout::Inventory::fromJson(QtJson::fromQt(m_client->machines()));
}

// The files are the truth: updraftctl may have advanced a plan since the last poll. What was seen of an unchanged plan
// stays on screen until the server answers again.
void RolloutPlans::load()
{
    const QList<RolloutView> before = m_views;
    m_views.clear();
    m_refused.clear();

    for (const auto& e : m_store.list())
    {
        if (!e.plan)
        {
            m_refused << q(e.file + ": " + e.error);
            continue;
        }

        RolloutView v
        {
            *e.plan,
            std::nullopt,
            {}
        };

        for (const RolloutView& old : before)
        {
            if (old.plan.id == v.plan.id && old.plan.revision == v.plan.revision)
            {
                v.seen = old.seen;
            }
        }

        if (!m_client->connected())
        {
            v.problem = QStringLiteral("Not connected to the fleet server, so nothing can be approved.");
        }
        else if (Plan::canonicalServer(m_client->server().toString().toStdString()) != v.plan.server)
        {
            v.problem = QStringLiteral("It belongs to another fleet server: %1").arg(q(v.plan.server));
        }
        else if (!v.seen)
        {
            v.problem = QStringLiteral("Asking the fleet server…");
        }

        if (!m_client->connected() || (!v.problem.isEmpty() && v.seen))
        {
            v.seen.reset();
        }

        m_views << v;
    }
}

void RolloutPlans::refresh()
{
    load();
    emit changed();

    if (!m_client->connected())
    {
        return;
    }

    const std::string server = Plan::canonicalServer(m_client->server().toString().toStdString());
    const QList<RolloutView> views = m_views;
    for (const RolloutView& v : views)
    {
        if (v.plan.server == server && !m_approving.contains(q(v.plan.id)))
        {
            observe(v);
        }
    }
}

void RolloutPlans::observe(const RolloutView& v)
{
    const QString id = q(v.plan.id);
    const QPointer<RolloutPlans> self(this);
    m_client->poll(q(rollout::Evidence::path(v.plan)),
                   [self, id, revision = v.plan.revision](int status, const QJsonObject& body)
                   {
                       if (self)
                       {
                           self->judge(id, revision, status, body);
                       }
                   });
}

void RolloutPlans::judge(const QString& id, std::int64_t revision, int status, const QJsonObject& body)
{
    if (m_approving.contains(id))
    {
        return;
    }

    for (RolloutView& v : m_views)
    {
        if (q(v.plan.id) != id || v.plan.revision != revision)
        {
            continue; // changed since the question was asked
        }

        std::string why;
        v.seen =
            status == 200 ? rollout::Evidence::read(v.plan, QtJson::fromQt(body), inventory(), &why) : std::nullopt;
        v.problem = v.seen ? QString()
                    : status == 404
                        ? QStringLiteral("This fleet server is too old to say what each machine reported. Update it.")
                        : QStringLiteral("The fleet server gave no usable answer. %1").arg(q(why));

        if (!v.seen)
        {
            break;
        }

        const Verdict verdict = Judge::evaluate(v.plan, *v.seen);

        if (Judge::record(&v.plan, *v.seen))
        {
            m_store.save(&v.plan); // refused if somebody else saved first: the next poll reads theirs
        }

        announce(v.plan, verdict);
        break;
    }

    emit changed();
}

// Told once: when this console finds the halt itself, or sees a plan it knew as running halted by somebody else. A plan
// that was already halted when the console started is not news. The same goes for a ring that can be approved.
void RolloutPlans::announce(const Plan& p, const Verdict& v)
{
    const QString id = q(p.id);
    const auto before = m_known.constFind(id);
    const bool known = before != m_known.constEnd();
    const bool halted = v.phase == rollout::Phase::Halted, ready = v.phase == rollout::Phase::Ready && v.next > 0;
    const bool knownRunning = known && before->phase != rollout::Phase::Halted;
    const bool becameReady =
        known && (before->phase != rollout::Phase::Ready || before->rings != p.approvedRings.size());
    m_known.insert(id, { v.phase, p.approvedRings.size() });

    if (halted && (v.newHalt || knownRunning))
    {
        emit notificationRaised(haltNotice(p, v));
    }

    if (ready && becameReady)
    {
        emit notificationRaised(readyNotice(p, v));
    }
}

notify::Notification RolloutPlans::readyNotice(const Plan& p, const Verdict& v)
{
    return
    {
        FleetEvents::kRings, QStringLiteral("ready:%1:%2").arg(q(p.id)).arg(p.approvedRings.size()),
        QStringLiteral("%1 is ready for ring %2").arg(q(p.name)).arg(v.next + 1),
        QStringLiteral("%1 stayed healthy. The next ring waits for your approval.").arg(q(p.ringName(v.next - 1))),
        notify::Severity::Info, QStringLiteral("page:rollouts")
    };
}

notify::Notification RolloutPlans::haltNotice(const Plan& p, const Verdict& v)
{
    return
    {
        FleetEvents::kRollouts,
        QStringLiteral("halt:%1:%2").arg(q(p.id)).arg(p.approvedRings.size()),
        QStringLiteral("%1 is halted").arg(q(p.name)),
        q(v.reason) + (v.next >= 0 ? QStringLiteral(" No further ring can be approved without an override.")
                                   : QStringLiteral(" Every ring is already approved; consider a recall.")),
        notify::Severity::Critical,
        QStringLiteral("page:rollouts")
    };
}

bool RolloutPlans::save(Plan plan)
{
    std::string why;
    const QString id = q(plan.id);
    const bool ok = !plan.started() && m_store.save(&plan, &why);

    if (!ok)
    {
        emit notice(plan.started() ? QStringLiteral("A ring of this rollout is approved, so its plan can't be changed.")
                                   : QStringLiteral("Couldn't save the rollout: %1.").arg(q(why)),
                    Tone::Danger);
    }

    refresh();

    if (ok)
    {
        emit saved(id);
    }

    return ok;
}

void RolloutPlans::remove(const QString& id)
{
    std::string why;
    if (!m_store.remove(id.toStdString(), &why))
    {
        emit notice(QStringLiteral("Couldn't delete the rollout: %1.").arg(q(why)), Tone::Danger);
    }

    refresh();
}

// ------------------------------------------------------------------------------------------------ approving

// The state is fetched again for the signature: the page may be a poll behind, and a failure in between must count.
void RolloutPlans::lookAgain(const Plan& p, Seen then)
{
    const QPointer<RolloutPlans> self(this);
    const QString id = q(p.id);
    const auto failed = [self, id]
    {
        if (self)
        {
            self->finish(id, QStringLiteral("The fleet server didn't answer, so nothing was approved."), Tone::Danger);
        }
    };

    m_client->request("GET", QStringLiteral("/admin/machines"), {},
                      [self, p, then, failed](int status, const QJsonObject& machines)
                      {
                          if (!self || status != 200)
                          {
                              return failed();
                          }

                          const auto inv = rollout::Inventory::fromJson(QtJson::fromQt(machines)["machines"]);
                          self->m_client->request("GET", q(rollout::Evidence::path(p)), {},
                                                  [self, p, inv, then, failed](int code, const QJsonObject& body)
                                                  {
                                                      const auto seen =
                                                          self && code == 200
                                                              ? rollout::Evidence::read(p, QtJson::fromQt(body), inv)
                                                              : std::nullopt;

                                                      if (!seen)
                                                      {
                                                          return failed();
                                                      }

                                                      then(*seen, inv);
                                                  });
                      });
}

void RolloutPlans::approveRing(const QString& id, const Decision& d)
{
    if (m_approving.contains(id))
    {
        return;
    }

    std::string why;
    const auto plan = m_store.load(id.toStdString(), &why);

    if (!plan)
    {
        emit notice(QStringLiteral("Couldn't read the rollout: %1.").arg(q(why)), Tone::Danger);
        return;
    }

    m_approving.insert(id);

    if (!publishes(*plan))
    {
        return look(*plan, d);
    }

    m_publishing->prepare(q(plan->version->policyFile),
                          [this, self = QPointer(this), plan = *plan, d](const QString& problem)
                          {
                              if (!self)
                              {
                                  return;
                              }

                              if (!problem.isEmpty())
                              {
                                  return finish(q(plan.id), QStringLiteral("Nothing was approved. %1").arg(problem),
                                                Tone::Danger);
                              }

                              look(plan, d);
                          });
}

void RolloutPlans::look(const Plan& plan, const Decision& d)
{
    lookAgain(plan,
              [this, plan, d](const Observation& o, const rollout::Inventory& inv)
              {
                  const QPointer<RolloutPlans> self(this);
                  m_client->request(
                      "GET", QStringLiteral("/admin/commands"), {},
                      [self, plan, d, o, inv](int status, const QJsonObject& body)
                      {
                          if (!self)
                          {
                              return;
                          }

                          if (status != 200)
                          {
                              return self->finish(
                                  q(plan.id),
                                  QStringLiteral("The fleet server didn't answer, so nothing was approved."),
                                  Tone::Danger);
                          }

                          self->approveSeen(plan, d, o, inv, QtJson::fromQt(body)["commands"]);
                      });
              });
}

void RolloutPlans::approveSeen(Plan plan, const Decision& d, const Observation& o, const rollout::Inventory& inv,
                               const base::Json& commands)
{
    const QString id = q(plan.id);
    std::string why;
    const Verdict now = Judge::evaluate(plan, o);

    if (Judge::record(&plan, o) && !m_store.save(&plan, &why))
    {
        return finish(id, QStringLiteral("Nothing was approved: %1.").arg(q(why)), Tone::Danger);
    }

    if (now.newHalt)
    {
        announce(plan, now);
    }

    if (now.phaseName() != d.phase || now.failures() != d.failures)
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
    const auto key = server ? keys::ApprovalKey() : keys::ApprovalKey::load(d.key);

    if (!server && !key.ok())
    {
        return finish(id, q(key.error), Tone::Danger);
    }

    const auto me = server ? std::nullopt : keys::KnownFleet::shared().holder(keys::ApprovalKey::publicKeyOf(key.key));
    const std::int64_t lastSerial = fleet::CommandBuilder::highestSerial(
        commands, me ? me->id : std::string(), fleet::CommandVerifier::highestAllowedSerial(base::Time::now()));
    publish::RingResult r = RingApproval::approve(
        plan, o, inv, policy,
        {
            key.key,
            d.reason.toStdString(),
            lastSerial,
            base::Time::now(),
            m_trust,
            server,
            d.machines,
            [this, &d](fleet::Command c)
            {
                return m_private ? m_private->seal(c, d.key, {})
                                 : fleet::BuiltCommand{ std::nullopt, "This console can't encrypt scripts." };
            }
        });

    if (!r.ok())
    {
        return finish(id, QStringLiteral("Nothing was approved. %1").arg(q(r.error)), Tone::Danger);
    }

    if (server)
    {
        return askServer(
            id, plan.version->policyFile, *policy, *r.changes,
            [this, id, r](const PolicyFile& approvedOne, const QString&) mutable
            {
                RingApproval::completed(&r, approvedOne);
                std::string bad;
                const QString name = q(r.plan.ringName(int(r.plan.approvedRings.size()) - 1));

                if (!m_store.save(&r.plan, &bad))
                {
                    return finish(
                        id, QStringLiteral("%1 is published, but the plan could not be saved: %2.").arg(name, q(bad)),
                        Tone::Danger);
                }

                finish(id,
                       QStringLiteral("%1 is approved by the fleet server and published (serial %2).")
                           .arg(name)
                           .arg(r.plan.approvedRings.back().policySerial),
                       Tone::Success);
            });
    }

    if (r.policy && !r.policy->write(plan.version->policyFile, &why))
    {
        return finish(id, QStringLiteral("Couldn't write the policy file: %1.").arg(q(why)), Tone::Danger);
    }

    if (!m_store.save(&r.plan, &why))
    {
        return finish(id, QStringLiteral("The ring was approved, but the plan could not be saved: %1.").arg(q(why)),
                      Tone::Danger);
    }

    const QString ring = q(r.plan.ringName(int(r.plan.approvedRings.size()) - 1));

    if (r.policy && publishes(plan))
    {
        return publish(
            id, *r.policy,
            QStringLiteral("%1 is approved (serial %2)").arg(ring).arg(r.plan.approvedRings.back().policySerial));
    }

    if (r.policy)
    {
        return finish(
            id,
            QStringLiteral("%1 is approved, in %2 (serial %3). Publish that file and its .sig so your machines see it.")
                .arg(ring, q(plan.version->policyFile))
                .arg(r.plan.approvedRings.back().policySerial),
            Tone::Success);
    }

    sendNext(std::move(r.plan), std::move(r.envelopes), 0, {}, {});
}

// `before` is what it was made for: if somebody else was first, the server refuses. An answer that got lost costs nothing: the policy there is
// then a newer one, which this copy takes over before the ring is looked at again.
void RolloutPlans::askServer(const QString& id, const std::string& file, const PolicyFile& before,
                             const publish::PolicyChanges& changes, Changed then)
{
    const base::Json body =
        base::Json().set("base", base::Crypto::sha256Hex(before.json)).set("changes", changes.toJson());
    m_client->request(
        "POST", QStringLiteral("/admin/policy"), QByteArray::fromStdString(body.dump()),
        [this, self = QPointer(this), id, file, then = std::move(then)](int status, const QJsonObject& answer)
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
                    id,
                    QStringLiteral("The fleet server did not approve it: %1").arg(answer.value(u"message").toString()),
                    Tone::Danger);
            }

            const PolicyFile now
            {
                answer.value(u"file").toString().toStdString(), answer.value(u"signature").toString().toStdString()
            };

            std::string why =
                m_trust.vouched(DocumentKind::Policy, Right::kPolicy, now.json, now.signature, base::Time::now());

            if (!why.empty())
            {
                return finish(
                    id, QStringLiteral("The fleet server published a policy that machines refuse: %1.").arg(q(why)),
                    Tone::Danger);
            }

            if (!now.write(file, &why))
            {
                return finish(id,
                              QStringLiteral("It is published, but your copy could not be written: %1.").arg(q(why)),
                              Tone::Danger);
            }

            QStringList warnings;

            for (const QJsonValue& w : answer.value(u"warnings").toArray())
            {
                warnings << w.toString();
            }

            then(now, warnings.join(QStringLiteral("; ")));
        });
}

// One command after the other. The plan already lists them all; one the server refuses is taken out again, and one
// without an answer stays until a later poll finds out whether it arrived.
void RolloutPlans::sendNext(Plan plan, std::vector<std::string> envelopes, std::size_t at,
                            std::vector<std::string> lost, QString problem)
{
    if (at < envelopes.size())
    {
        const QPointer<RolloutPlans> self(this);
        const QByteArray body = QByteArray::fromStdString(envelopes[at]);
        m_client->request("POST", QStringLiteral("/admin/commands"), body,
                          [self, plan, envelopes, at, lost, problem](int status, const QJsonObject& reply) mutable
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
                                  problem = status == 0 ? QStringLiteral("the fleet server didn't answer")
                                                        : reply.value(u"message").toString();
                              }

                              self->sendNext(std::move(plan), std::move(envelopes), at + 1, std::move(lost), problem);
                          });
        return;
    }

    const QString id = q(plan.id), ring = q(plan.ringName(int(plan.approvedRings.size()) - 1));
    Judge::forgetSends(&plan, lost, plan.approvedRings.back().at);

    std::string why;
    if (!m_store.save(&plan, &why))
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

void RolloutPlans::finish(const QString& id, const QString& text, Tone tone)
{
    m_approving.remove(id);
    emit notice(text, tone);
    refresh();
    m_client->refresh(); // the sent commands are in the page's other list too
}

void RolloutPlans::publish(const QString& id, const PolicyFile& policy, const QString& signedText)
{
    m_approving.insert(id);
    m_publishing->publish(
        policy, m_trust,
        [this, self = QPointer(this), id, policy, signedText, to = m_publishing->name()](const Publishing::Outcome& out)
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
                   (signedText.isEmpty()
                        ? QStringLiteral("Not published: %1")
                        : signedText + QStringLiteral(", but not published: %1 Then use Publish again."))
                       .arg(q(out.why)),
                   Tone::Danger);
        });
}

// Somebody else published first, so this policy never will be. The file becomes theirs, and a ring that no machine will see
// is taken back, so that it can be approved again.
QString RolloutPlans::overtaken(const QString& id, const PolicyFile& ours, const PolicyFile& theirs)
{
    if (!m_trust.vouched(DocumentKind::Policy, Right::kPolicy, theirs.json, theirs.signature, base::Time::now())
             .empty())
    {
        return QStringLiteral("Not published: another policy is there, and nobody of your fleet approved it.");
    }

    std::string why;
    auto plan = m_store.load(id.toStdString(), &why);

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

    if (!m_store.save(&*plan, &why))
    {
        return QStringLiteral("Not published, and the plan could not be saved: %1.").arg(q(why));
    }

    return QStringLiteral(
        "Not published: somebody else changed the policy first. This ring is open again. Review it and approve again.");
}

void RolloutPlans::publishAgain(const QString& id)
{
    const RolloutView* v = view(id);

    if (!v || !publishes(v->plan) || m_approving.contains(id))
    {
        return;
    }

    std::string why;
    const auto policy = PolicyFile::read(v->plan.version->policyFile, &why);

    if (!policy)
    {
        emit notice(QStringLiteral("Not published: %1.").arg(q(why)), Tone::Danger);
        return;
    }

    if (why = m_trust.vouched(DocumentKind::Policy, Right::kPolicy, policy->json, policy->signature, base::Time::now());
        !why.empty())
    {
        emit notice(QStringLiteral("Not published: %1.").arg(q(why)), Tone::Warning);
        return;
    }

    publish(id, *policy, {});
}

void RolloutPlans::setPublishing(Publishing* publishing)
{
    m_publishing = publishing;
    connect(publishing, &Publishing::changed, this, &RolloutPlans::changed);
    emit changed();
}

std::vector<std::string> RolloutPlans::wayBack(const PolicyFile& policy, const Plan& p)
{
    return p.version ? publish::WayBack::targets(policy.json, RingApproval::recallOf(policy, p), p.version->product,
                                                 p.version->version)
                     : std::vector<std::string>();
}

namespace
{

const char* const kOtherVersions =
    "Nothing was recalled: the policy has changed, and machines would go back to another version. Review it again.";

}

void RolloutPlans::recall(const QString& id, const keys::KeyRef& which, const std::vector<std::string>& back)
{
    const RolloutView* v = view(id);

    if (!v || !v->plan.version || m_approving.contains(id))
    {
        return;
    }

    if (!publishes(v->plan))
    {
        return recallNow(id, which, back);
    }

    m_approving.insert(id);
    m_publishing->prepare(q(v->plan.version->policyFile),
                          [this, self = QPointer(this), id, which, back](const QString& problem)
                          {
                              if (!self)
                              {
                                  return;
                              }

                              if (!problem.isEmpty())
                              {
                                  return finish(id, QStringLiteral("Nothing was recalled. %1").arg(problem),
                                                Tone::Danger);
                              }

                              if (m_publishing->byServer())
                              {
                                  return recallByServer(id, which, back);
                              }

                              m_approving.remove(id);
                              recallNow(id, which, back);
                          });
}

// The server approves the recall. That machines which have the version leave it needs the person's word beside it.
void RolloutPlans::recallByServer(const QString& id, const keys::KeyRef& which, const std::vector<std::string>& back)
{
    std::string why;
    const auto plan = m_store.load(id.toStdString(), &why);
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
        why = key.ok() ? publish::WayBack::allow(plan->version->product, plan->version->version, back, key.key, m_trust,
                                                 base::Time::now(), &changes)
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

    askServer(
        id, plan->version->policyFile, *policy, changes,
        [this, id, plan = *plan, what, leave, stay](const PolicyFile&, const QString& warnings) mutable
        {
            plan.note(base::Time::now(),
                      "Recalled " + plan.version->product + " " + plan.version->version + " in the policy.");
            m_store.save(&plan);
            const QString text =
                leave
                    ? QStringLiteral("%1 is recalled and published. Machines on it go back at their next check.")
                          .arg(what)
                    : QStringLiteral(
                          "%1 is recalled and published. Machines on it keep it until a person approves that they may go back.%2")
                          .arg(what, stay.isEmpty() ? QString() : QStringLiteral(" (%1)").arg(stay));
            finish(id, text + (warnings.isEmpty() ? QString() : QStringLiteral(" (%1)").arg(warnings)),
                   leave ? Tone::Success : Tone::Warning);
        });
}

void RolloutPlans::recallNow(const QString& id, const keys::KeyRef& which, const std::vector<std::string>& back)
{
    const RolloutView* v = view(id);

    if (!v || !v->plan.version)
    {
        return;
    }

    Plan plan = v->plan;
    const rollout::VersionChange change = *plan.version;
    const base::TimePoint now = v->seen ? v->seen->now : base::Time::now();
    std::string why;
    std::vector<std::string> warnings;
    const auto key = keys::ApprovalKey::load(which);

    if (!key.ok())
    {
        emit notice(q(key.error), Tone::Danger);
        return;
    }

    const auto policy = PolicyFile::read(change.policyFile, &why);

    if (policy && wayBack(*policy, plan) != back)
    {
        emit notice(QString::fromLatin1(kOtherVersions), Tone::Danger);
        return;
    }

    const auto recalled =
        policy ? RingApproval::recall(*policy, plan, key.key, m_trust, &why, &warnings) : std::nullopt;

    if (!recalled || !recalled->write(change.policyFile, &why))
    {
        emit notice(QStringLiteral("Nothing was recalled: %1").arg(q(why)), Tone::Danger);
        return;
    }

    plan.note(now, "Recalled " + change.product + " " + change.version + " in the policy.");
    m_store.save(&plan);

    if (publishes(plan))
    {
        return publish(id, *recalled,
                       QStringLiteral("The recall of %1 %2 is approved").arg(q(change.product), q(change.version)));
    }

    emit notice(
        QStringLiteral(
            "%1 %2 is recalled in %3. Publish that file and its .sig; machines on it then go back at their next check. (%4)")
            .arg(q(change.product), q(change.version), q(change.policyFile), q(base::Text::join(warnings, "; "))),
        Tone::Success);
    refresh();
}

// ------------------------------------------------------------------------------------------------ dialogs

Plan RolloutPlans::fresh() const
{
    Plan p;
    p.id = Plan::newId();
    p.created = base::Time::now();
    p.server = Plan::canonicalServer(m_client->server().toString().toStdString());

    for (const char* r : { "5%", "25%", "everyone" })
    {
        p.rings.push_back(*rollout::PlanCodec::ringFromText(r));
    }

    for (const auto& e : m_store.list())
    {
        if (!e.plan || !e.plan->version || e.plan->server != p.server)
        {
            continue;
        }

        std::error_code gone;
        p.rings = e.plan->rings;

        p.version =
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
    const std::string published = m_publishing ? m_publishing->workingCopy().toStdString() : std::string();

    if (published.empty() || !std::filesystem::is_regular_file(base::Fs::path(published), gone))
    {
        return p;
    }

    if (!p.version)
    {
        p.version = rollout::VersionChange
        {
            {},
            {},
            "stable",
            {}
        };
    }

    p.version->policyFile = published;
    return p;
}

// A rollout planned over an old copy would only be refused when its first ring is approved.
void RolloutPlans::withCurrentPolicy(std::function<void()> then)
{
    if (!m_publishing || !m_publishing->on())
    {
        return then();
    }

    m_publishing->bringUpToDate(
        [this, self = QPointer(this), then = std::move(then)](const QString& why)
        {
            if (!self)
            {
                return;
            }

            if (!why.isEmpty())
            {
                emit notice(why, Tone::Warning);
            }

            then();
        });
}

void RolloutPlans::askCreateFor(const QString& product, const QString& version)
{
    withCurrentPolicy(
        [this, product, version]
        {
            Plan p = fresh();

            if (!p.version)
            {
                p.version = rollout::VersionChange
                {
                    {},
                    {},
                    "stable",
                    {}
                };
            }

            p.version->product = product.toStdString();
            p.version->version = version.toStdString();
            askCreateFrom(p);
        });
}

void RolloutPlans::askCreate()
{
    if (!m_client->configured())
    {
        emit notice(QStringLiteral("Connect to a fleet server first: a rollout is judged by its reports."),
                    Tone::Danger);
        return;
    }

    withCurrentPolicy(
        [this]
        {
            askCreateFrom(fresh());
        });
}

void RolloutPlans::askCreateFrom(const Plan& draft, std::function<void()> saved)
{
    if (!m_client->configured())
    {
        emit notice(QStringLiteral("Connect to a fleet server first: a rollout is judged by its reports."),
                    Tone::Danger);
        return;
    }

    if (m_ask.plan)
    {
        m_ask.plan(inventory(), draft,
                   [this, self = QPointer(this), saved = std::move(saved)](const Plan& p)
                   {
                       if (self && save(p) && saved)
                       {
                           saved();
                       }
                   });
    }
}

void RolloutPlans::askEdit(const QString& id)
{
    const RolloutView* v = view(id);
    if (v && !v->plan.started() && m_ask.plan)
    {
        m_ask.plan(inventory(), v->plan,
                   [this, self = QPointer(this)](const Plan& p)
                   {
                       if (self)
                       {
                           save(p);
                       }
                   });
    }
}

void RolloutPlans::askDelete(const QString& id)
{
    const RolloutView* v = view(id);

    if (!v || !m_ask.sure)
    {
        return;
    }

    m_ask.sure(
        {
            QStringLiteral("Delete rollout"),
            QStringLiteral(
                "Delete the rollout “%1” and its record? Rings that were approved stay approved; no machine changes.")
                .arg(q(v->plan.name)),
            QStringLiteral("Delete")
        },
        [this, self = QPointer(this), id]
        {
            if (self)
            {
                remove(id);
            }
        });
}

QString RolloutPlans::whom(const std::vector<std::string>& ids) const
{
    constexpr std::size_t kNamed = 8;
    QStringList names;

    for (std::size_t i = 0; i < std::min(ids.size(), kNamed); ++i)
    {
        names << (m_names.of ? m_names.of(ids[i]) : q(ids[i]).left(12));
    }

    if (ids.size() > kNamed)
    {
        names << QStringLiteral("and %1 more").arg(ids.size() - kNamed);
    }

    return names.join(QStringLiteral(", "));
}

void RolloutPlans::askApprove(const QString& id)
{
    const RolloutView* v = view(id);

    if (!v || !v->seen || !m_ask.approve)
    {
        return;
    }

    const Verdict verdict = Judge::evaluate(v->plan, *v->seen);
    std::string why;
    const auto policy = v->plan.version ? PolicyFile::read(v->plan.version->policyFile, &why) : std::nullopt;
    const publish::RingProposal proposal = RingApproval::propose(v->plan, *v->seen, inventory(), policy);

    if (!proposal.problem.empty())
    {
        emit notice(q(why.empty() ? proposal.problem : why), Tone::Danger);
        return;
    }

    const bool over = !verdict.canApprove();

    ApprovalQuestion ask
    {
        q(v->plan.ringName(verdict.next)),
        q(proposal.summary),
        {},
        over ? QStringLiteral("Override and approve") : QStringLiteral("Approve this ring"),
        false,
        over,
        byServer(v->plan)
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

    if (const QString doubt = m_names.doubts ? m_names.doubts(proposal.machines) : QString(); !doubt.isEmpty())
    {
        ask.warning += (ask.warning.isEmpty() ? QString() : QStringLiteral("\n")) + doubt;
    }

    for (const std::string& w : proposal.warnings)
    {
        ask.warning += (ask.warning.isEmpty() ? QString() : QStringLiteral("\n")) + q(w);
    }

    m_ask.approve(ask,
                  [this, self = QPointer(this), id, phase = verdict.phaseName(), failures = verdict.failures(),
                   machines = proposal.machines](const ApprovalQuestion::Approved& s)
                  {
                      if (self)
                      {
                          approveRing(id, { s.key, s.reason, phase, failures, machines });
                      }
                  });
}

// The person approves for the versions shown here, so they come from the newest policy there is.
void RolloutPlans::askRecall(const QString& id)
{
    const RolloutView* v = view(id);

    if (!v || !v->plan.version || !m_ask.approve)
    {
        return;
    }

    if (!publishes(v->plan))
    {
        return askRecallOf(*v);
    }

    withCurrentPolicy(
        [this, id]
        {
            if (const RolloutView* now = view(id))
            {
                askRecallOf(*now);
            }
        });
}

void RolloutPlans::askRecallOf(const RolloutView& v)
{
    const rollout::VersionChange c = *v.plan.version;
    const QString id = q(v.plan.id);
    std::string why;
    const auto policy = PolicyFile::read(c.policyFile, &why);

    if (!policy)
    {
        emit notice(QStringLiteral("Nothing was recalled: %1").arg(q(why)), Tone::Danger);
        return;
    }

    const std::vector<std::string> back = wayBack(*policy, v.plan);
    const QString older =
        q(publish::WayBack::said(policy->json, RingApproval::recallOf(*policy, v.plan), c.product, c.version));
    const bool done = !policy->json.empty() &&
                      RingApproval::recallOf(*policy, v.plan).empty(); // what is left is to let machines go back

    if (done && back.empty())
    {
        emit notice(QStringLiteral("%1 %2 is recalled already.").arg(q(c.product), q(c.version)), Tone::Neutral);
        return;
    }

    const QString summary =
        done
            ? QStringLiteral(
                  "%1 %2 is recalled already. Machines on it or an older version may go back to %3, for %4 days.")
                  .arg(q(c.product), q(c.version), older)
                  .arg(StepBack::kMaxDays)
            : QStringLiteral("Recalls %1 %2 in %3. %4 machines on it%6 go back to %5, and this rollout can't go on.")
                  .arg(q(c.product), q(c.version), q(c.policyFile),
                       publishes(v.plan) ? QStringLiteral("It is published at once:")
                                         : QStringLiteral("Once you publish the file,"),
                       back.empty() ? QStringLiteral("the version before") : older,
                       back.empty() ? QString()
                                    : QStringLiteral(" or an older version may, for %1 days,").arg(StepBack::kMaxDays));
    ApprovalQuestion ask
    {
        done ? QStringLiteral("Let machines go back") : QStringLiteral("Recall version"),
        summary,
        {},
        done ? QStringLiteral("Approve") : QStringLiteral("Approve the recall")
    };

    if (byServer(v.plan) && !done)
    {
        ask.withoutKey = QStringLiteral("Without your key, machines that have %1 keep it.").arg(q(c.version));
    }

    if (byServer(v.plan) && back.empty())
    {
        ask.byServer = true; // nobody goes back, so there is nothing for a person to allow
    }

    m_ask.approve(ask,
                  [this, self = QPointer(this), id, back](const ApprovalQuestion::Approved& s)
                  {
                      if (self)
                      {
                          recall(id, s.key, back);
                      }
                  });
}

} // namespace updraft::fleet_ui
