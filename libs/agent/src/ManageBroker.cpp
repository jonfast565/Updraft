#include "updraft/agent/ManageBroker.h"

#include "updraft/agent/ManagedSystem.h"
#include "updraft/agent/SessionEnding.h"
#include "updraft/base/Platform.h"
#include "updraft/base/Url.h"

#include <algorithm>
#include <utility>

namespace updraft::agent
{

using manage::HostSession;

ManageBroker::ManageBroker(io::Scheduler& scheduler, Options options, Host host)
    : m_scheduler(scheduler),
      m_opt(std::move(options)),
      m_host(std::move(host))
{
    if (!m_opt.machine)
    {
        m_opt.machine = ManagedSystem::here();
    }
}

ManageBroker::~ManageBroker()
{
    ++*m_turn;
    m_session.reset();
}

std::string ManageBroker::start(const fleet::Command& c, const fleet::ApprovedBy& by)
{
    const std::string who = by.describe();
    std::string why = refusal(c);

    if (why.empty())
    {
        why = open(c);
    }

    if (!why.empty())
    {
        m_host.log("warn", "services and logs: " + who + " asked for them: refused (" + why + ")");
        return why;
    }

    m_id = c.id;
    m_who = who;
    return {};
}

// What the owner's settings allow. Control that is off is refused, never made less: the operator would think they have
// it.
std::string ManageBroker::refusal(const fleet::Command& c) const
{
    if (!m_opt.config.enabled)
    {
        return "manage-off";
    }

    if (c.manage.control && !m_opt.config.control)
    {
        return "manage-control-off";
    }

    if (c.manage.control && m_opt.twoPeople())
    {
        return "cosign"; // one person would do alone what is wanted from two
    }

    const auto relay = base::Url::parse(c.manage.relay);
    const auto server = base::Url::parse(m_opt.reportUrl);
    if (!relay || !server || server->host().empty() || relay->host() != server->host())
    {
        return "relay-host";
    }

    if (m_session)
    {
        return "busy";
    }

    return m_opt.connect && m_opt.machine ? "" : "unsupported";
}

std::string ManageBroker::open(const fleet::Command& c)
{
    using fleet::SessionProof;
    const fleet::ManageGrant& grant = c.manage;

    if (!m_opt.identity || !m_opt.identity->joined())
    {
        return "key";
    }

    HostSession::Options options = m_opt.session;
    options.session = grant.session;
    options.viewerKey = grant.viewerKey;
    options.machineId = m_opt.machineId;
    options.system = base::Platform::osName(base::Platform::currentOs());
    options.control = grant.control;
    options.machine = m_opt.machine;
    options.limits.longest = std::chrono::minutes(std::min(grant.minutes, m_opt.config.maxMinutes));
    HostSession::Events events;
    const int turn = ++*m_turn;

    events.live = [this, turn]
    {
        const auto when = [this]
        {
            onLive();
        };

        later(turn, when);
    };

    events.acted = [this, turn](const HostSession::Acted& a)
    {
        auto when = [this, a]
        {
            onActed(a);
        };

        later(turn, std::move(when));
    };

    events.ended = [this, turn](const HostSession::Summary& s)
    {
        auto when = [this, s]
        {
            onEnded(s);
        };

        later(turn, std::move(when));
    };

    m_session = std::make_unique<HostSession>(std::move(options), std::move(events));

    const std::string text = SessionProof::text(grant.session, grant.viewerKey, m_session->publicKey(), m_opt.machineId,
                                                SessionProof::Use::Manage);

    m_session->start({ m_opt.identity->key(), m_opt.identity->sign(DocumentKind::Session, text) },
                     m_opt.connect(grant.relay, grant.session, m_opt.ticket(grant.session)));
    return {};
}

void ManageBroker::later(int turn, std::function<void()> f)
{
    auto path = [now = m_turn, turn, f = std::move(f)]
    {
        if (*now == turn)
        {
            f();
        }
    };

    m_scheduler.post(std::move(path));
}

void ManageBroker::onLive()
{
    m_host.log("info", "services and logs: " + m_who + " opened them");
    m_host.notice(m_who + " opened this computer's services and logs");
}

void ManageBroker::onActed(const HostSession::Acted& a)
{
    m_host.log(a.code.empty() ? "info" : "warn",
               "services and logs: " + m_who + ": " + a.what + (a.code.empty() ? "" : ": not done (" + a.code + ")"));
}

void ManageBroker::onEnded(const HostSession::Summary& s)
{
    m_session.reset();

    const SessionEnding& ending = SessionEnding::of(s.reason);
    std::string detail = ending.words;

    if (s.started)
    {
        detail += ", " + std::to_string(s.seconds) + " seconds, " + std::to_string(s.acts) +
                  (s.acts == 1 ? " action" : " actions");
    }

    m_host.log(ending.applied() ? "info" : "warn",
               "services and logs: " + m_who + ": " + (s.started ? "ended" : "did not start") + ", " + detail);

    if (s.started)
    {
        m_host.notice(m_who + " closed this computer's services and logs");
    }

    const std::string id = std::exchange(m_id, {});

    m_host.chunk(id, { 1, "out", detail + "\n" });
    m_host.result(id, ending.outcome, s.reason);
}

} // namespace updraft::agent
