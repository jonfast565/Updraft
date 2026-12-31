#include "updraft/console_core/RolloutPlans.h"

#include "rollouts/PolicyRelease.h"
#include "rollouts/RecallSender.h"
#include "rollouts/RingSender.h"
#include "rollouts/RolloutHost.h"
#include "rollouts/RolloutQuestions.h"
#include "updraft/console_core/FleetEvents.h"
#include "updraft/qt_convert/QtJson.h"
#include "updraft/rollout/Evidence.h"
#include "updraft/rollout/Judge.h"

#include <QJsonObject>
#include <QPointer>

#include <memory>
#include <utility>

namespace updraft::fleet_ui
{

using rollout::Judge;
using rollout::Plan;
using rollout::Verdict;
using ui_style::Tone;

QString RolloutPlans::q(const std::string& s)
{
    return QString::fromStdString(s);
}

// The parts, and itself as they know it.
class RolloutPlans::Parts final : public RolloutHost
{
public:
    explicit Parts(RolloutPlans& plans)
        : policies(*this),
          rings(*this, policies),
          recalls(*this, policies),
          questions(*this),
          m_plans(plans)
    {}

    QPointer<QObject> guard() override { return &m_plans; }

    QtFleetClient* client() const override { return m_plans.m_client; }

    publish::PlanStore& store() override { return m_plans.m_store; }

    Publishing* publishing() const override { return m_plans.m_publishing; }

    const Trust& trust() const override { return m_plans.m_trust; }

    PrivateScripts* scripts() const override { return m_plans.m_private; }

    const Ask& ask() const override { return m_plans.m_ask; }

    const Names& names() const override { return m_plans.m_names; }

    const RolloutView* view(const QString& id) const override { return m_plans.view(id); }

    rollout::Inventory inventory() const override { return m_plans.inventory(); }

    bool busy(const QString& id) const override { return m_plans.m_approving.contains(id); }

    void begin(const QString& id) override { m_plans.m_approving.insert(id); }

    void release(const QString& id) override { m_plans.m_approving.remove(id); }

    void finish(const QString& id, const QString& text, Tone tone) override { m_plans.finish(id, text, tone); }

    void announce(const Plan& p, const Verdict& v) override { m_plans.announce(p, v); }

    void notice(const QString& text, Tone tone) override { emit m_plans.notice(text, tone); }

    void refresh() override { m_plans.refresh(); }

    bool save(const Plan& plan) override { return m_plans.save(plan); }

    void remove(const QString& id) override { m_plans.remove(id); }

    void approveRing(const QString& id, const Decision& d) override { m_plans.approveRing(id, d); }

    void recall(const QString& id, const keys::KeyRef& which, const std::vector<std::string>& back) override
    {
        m_plans.recall(id, which, back);
    }

    PolicyRelease policies;
    RingSender rings;
    RecallSender recalls;
    RolloutQuestions questions;

private:
    RolloutPlans& m_plans;
};

RolloutPlans::RolloutPlans(QtFleetClient* client, const QString& dir, QObject* parent)
    : QObject(parent),
      m_client(client),
      m_parts(std::make_unique<Parts>(*this)),
      m_store(dir.toStdString())
{
    connect(m_client, &QtFleetClient::machinesChanged, this, &RolloutPlans::refresh);

    const auto onConnectionChanged = [this](bool ok)
    {
        if (!ok)
        {
            refresh();
        }
    };

    connect(m_client, &QtFleetClient::connectionChanged, this, onConnectionChanged);
    refresh();
}

RolloutPlans::~RolloutPlans() = default;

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

void RolloutPlans::keepSeen(const QList<RolloutView>& before, RolloutView* view)
{
    for (const RolloutView& old : before)
    {
        if (old.plan.id == view->plan.id && old.plan.revision == view->plan.revision)
        {
            view->seen = old.seen;
        }
    }
}

// The files are the truth: updraftctl may have advanced a plan since the last poll. What was seen of an unchanged plan
// stays on screen until the server answers again.
void RolloutPlans::load()
{
    const QList<RolloutView> before = m_views;

    m_views.clear();
    m_refused.clear();

    for (const auto& stored : m_store.list())
    {
        if (!stored.plan)
        {
            m_refused << q(stored.file + ": " + stored.error);
            continue;
        }

        RolloutView view
        {
            *stored.plan,
            std::nullopt,
            {}
        };

        keepSeen(before, &view);

        if (!m_client->connected())
        {
            view.problem = QStringLiteral("Not connected to the fleet server, so nothing can be approved.");
        }
        else if (Plan::canonicalServer(m_client->server().toString().toStdString()) != view.plan.server)
        {
            view.problem = QStringLiteral("It belongs to another fleet server: %1").arg(q(view.plan.server));
        }
        else if (!view.seen)
        {
            view.problem = QStringLiteral("Asking the fleet server…");
        }

        if (!m_client->connected() || (!view.problem.isEmpty() && view.seen))
        {
            view.seen.reset();
        }

        m_views << view;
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

    const auto onEvidence = [self, id, revision = v.plan.revision](int status, const QJsonObject& body)
    {
        if (self)
        {
            self->judge(id, revision, status, body);
        }
    };

    m_client->poll(q(rollout::Evidence::path(v.plan)), onEvidence);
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
        v.problem = v.seen ? QString() : QStringLiteral("The fleet server gave no usable answer. %1").arg(q(why));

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
    const bool halted = v.phase == rollout::Phase::Halted;
    const bool ready = v.phase == rollout::Phase::Ready && v.next > 0;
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

void RolloutPlans::approveRing(const QString& id, const Decision& d)
{
    m_parts->rings.approve(id, d);
}

void RolloutPlans::recall(const QString& id, const keys::KeyRef& which, const std::vector<std::string>& back)
{
    m_parts->recalls.recall(id, which, back);
}

void RolloutPlans::publishAgain(const QString& id)
{
    m_parts->policies.publishAgain(id);
}

Plan RolloutPlans::fresh() const
{
    return m_parts->questions.fresh();
}

void RolloutPlans::askCreateFor(const QString& product, const QString& version)
{
    m_parts->questions.createFor(product, version);
}

void RolloutPlans::askCreate()
{
    m_parts->questions.create();
}

void RolloutPlans::askCreateFrom(const Plan& draft, std::function<void()> saved)
{
    m_parts->questions.createFrom(draft, std::move(saved));
}

void RolloutPlans::askEdit(const QString& id)
{
    m_parts->questions.edit(id);
}

void RolloutPlans::askDelete(const QString& id)
{
    m_parts->questions.remove(id);
}

void RolloutPlans::askApprove(const QString& id)
{
    m_parts->questions.approve(id);
}

void RolloutPlans::askRecall(const QString& id)
{
    m_parts->questions.recall(id);
}

void RolloutPlans::finish(const QString& id, const QString& text, Tone tone)
{
    m_approving.remove(id);
    emit notice(text, tone);
    refresh();
    m_client->refresh(); // the sent commands are in the page's other list too
}

void RolloutPlans::setPublishing(Publishing* publishing)
{
    m_publishing = publishing;
    connect(publishing, &Publishing::changed, this, &RolloutPlans::changed);
    emit changed();
}

} // namespace updraft::fleet_ui
