#include "updraft/agent_sessions/FilesBroker.h"

#include "updraft/base/Platform.h"

#include <algorithm>
#include <utility>

namespace updraft::agent
{

using file_session::HostSession;

FilesBroker::FilesBroker(io::Scheduler& scheduler, Options options, Host host)
    : SessionBroker(scheduler, std::move(options.access), std::move(host)),
      m_files(options.files),
      m_limits(options.limits)
{}

FilesBroker::~FilesBroker()
{
    forget();
    m_session.reset();
    m_files.carry({}, nullptr);
}

// What is off is refused, never made less: the operator would think they have it.
std::string FilesBroker::refusal(const fleet::Command& c) const
{
    if (!m_files.config().enabled)
    {
        return "files-off";
    }

    if (c.files.change && !m_files.config().change)
    {
        return "files-change-off";
    }

    if (c.files.change && twoPeople())
    {
        return "cosign"; // one person would do alone what is wanted from two
    }

    return refusedRelay(c.files.relay);
}

std::string FilesBroker::open(const fleet::Command& c)
{
    const int minutes = std::min(c.files.minutes, m_files.config().maxMinutes);
    HostSession::Options options;
    options.limits = m_limits;
    options.disk = &m_files.disk();
    options.reach = m_files.reach();
    options.desk = &m_files.desk();
    options.talk.account = c.account;
    options.talk.by = who();
    options.talk.change = c.files.change;
    options.talk.limited = !m_files.config().folders.empty();
    options.talk.atOnce = std::uint32_t(m_files.config().atOnce);
    options.talk.seconds = std::uint32_t(minutes) * 60;
    options.talk.system = base::Platform::osName(base::Platform::currentOs());

    const auto looked = [this](const std::string& path)
    {
        if (m_session)
        {
            log(true, who() + " looked into " + path);
        }
    };

    options.talk.looked = back(looked);

    const auto live = [this]
    {
        onLive();
    };

    const auto ended = [this](const HostSession::Summary& s)
    {
        onEnded(s);
    };

    HostSession::Events events;
    events.ended = back(ended);

    events.wake = [this]
    {
        m_files.wake();
    };

    // what they asked for last time goes on before anything else is said
    events.live = [this, account = c.account, told = back(live)](const std::shared_ptr<files::Courier>& courier)
    {
        m_files.carry(account, courier);
        told();
    };

    m_session =
        join<HostSession>(c.files, std::move(options), std::move(events), minutes, fleet::SessionProof::Use::Files);

    return m_session ? "" : "key";
}

void FilesBroker::onLive()
{
    log(true, who() + " opened them");
    host().notice(who() + " opened this computer's files");
}

void FilesBroker::onEnded(const HostSession::Summary& s)
{
    m_files.carry({}, nullptr);
    m_session.reset();

    std::string detail;

    if (s.started)
    {
        detail = ", " + std::to_string(s.seconds) + " seconds, " + std::to_string(s.acts) +
                 (s.acts == 1 ? " operation" : " operations");
    }

    ended(s.started, s.reason, detail, who() + " closed this computer's files", s.reason);
}

} // namespace updraft::agent
