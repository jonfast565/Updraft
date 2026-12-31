// +--------------------------------------------------------------------------------------------------+
// | File:        SessionBroker.h                                                                     |
// | Description: What sessions from signed commands have in common, whatever they are for: who may   |
// |              start one, the proof of this machine's key, the way back to the engine's thread,    |
// |              and what the history says.                                                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent_run/ScriptChunk.h"
#include "updraft/agent_sessions/Export.h"
#include "updraft/agent_sessions/SessionAccess.h"
#include "updraft/base/Platform.h"
#include "updraft/fleet/ApprovedBy.h"
#include "updraft/fleet/Command.h"
#include "updraft/fleet/SessionProof.h"
#include "updraft/io/Scheduler.h"

#include <algorithm>
#include <chrono>
#include <functional>
#include <memory>
#include <string>
#include <utility>

namespace updraft::agent
{

// What sessions from signed commands have in common, whatever they are for: who may start one, the proof of this
// machine's key, the way back to the engine's thread, and what the history says. One at a time.
class UPDRAFT_AGENT_SESSIONS_EXPORT SessionBroker
{
public:
    struct Host
    {
        std::function<void(const std::string& id, const std::string& outcome, const std::string& code)> result; // final
        std::function<void(const std::string& id, const ScriptChunk&)> chunk; // one line of output: how it went
        std::function<void(const std::string& level, const std::string& message)> log; // the machine's history
        std::function<void(const std::string& text)> notice; // for whoever sits at the machine
    };

    SessionBroker(io::Scheduler& scheduler, SessionAccess access, Host host);
    virtual ~SessionBroker();
    SessionBroker(const SessionBroker&) = delete;
    SessionBroker& operator=(const SessionBroker&) = delete;

    // "" when the agent is joining the relay for it, else why not: what the class refuses, cosign, relay-host, busy,
    // unsupported or key.
    std::string start(const fleet::Command& c, const fleet::ApprovedBy& by);

    virtual bool active() const = 0;

    // Whether that relay is on the host of the fleet server the machine reports to.
    static bool relayIsOurs(const std::string& relay, const std::string& reportUrl);

protected:
    // What the owner's settings allow. Nothing in a command can change them.
    virtual std::string refusal(const fleet::Command& c) const = 0;
    virtual std::string open(const fleet::Command& c) = 0;
    virtual std::string subject() const = 0; // "terminal", as the history begins its lines
    virtual std::string asked() const = 0;   // "asked for one"

    // The same for every kind: relay-host, busy or unsupported.
    std::string refusedRelay(const std::string& relay) const;

    bool twoPeople() const { return m_access.twoPeople(); }

    const std::string& who() const { return m_who; }

    const Host& host() const { return m_host; }

    void log(bool well, const std::string& text) const; // "terminal: ..."

    // The session of a grant, joined to its relay; none when this machine has no key of its own.
    template <class Session, class Grant>
    std::unique_ptr<Session> join(const Grant& grant, typename Session::Options options,
                                  typename Session::Events events, int mostMinutes, fleet::SessionProof::Use use) const
    {
        if (!m_access.identity || !m_access.identity->joined())
        {
            return nullptr;
        }

        options.session = grant.session;
        options.viewerKey = grant.viewerKey;
        options.machineId = m_access.machineId;
        options.limits.longest = std::chrono::minutes(std::min(grant.minutes, mostMinutes));

        auto session = std::make_unique<Session>(std::move(options), std::move(events));

        const std::string text =
            fleet::SessionProof::text(grant.session, grant.viewerKey, session->publicKey(), m_access.machineId, use);

        session->start({ m_access.identity->key(), m_access.identity->sign(DocumentKind::Session, text) },
                       m_access.connect(grant.relay, grant.session, m_access.ticket(grant.session)));

        return session;
    }

    // `f`, to be called on any thread: it runs on the engine's, unless the session that is being opened is over by
    // then.
    template <class F>
    auto back(F f) const
    {
        return [scheduler = &m_scheduler, now = m_turn, turn = *m_turn, f = std::move(f)](const auto&... what)
        {
            auto run = [now, turn, f, what...]
            {
                if (*now == turn)
                {
                    f(what...);
                }
            };

            scheduler->post(std::move(run));
        };
    }

    // The last word on a session: in the history, to whoever sits there and to the command. `code`: what the result
    // says of the reason.
    void ended(bool started, const std::string& reason, const std::string& detail, const std::string& closed,
               const std::string& code);

    void forget() { ++*m_turn; } // nothing that is under way comes back: before the session goes

private:
    io::Scheduler& m_scheduler;
    SessionAccess m_access;
    Host m_host;
    std::string m_id;
    std::string m_who;
    std::shared_ptr<int> m_turn =
        std::make_shared<int>(0); // the session's number; outlives this object in what is posted
};

} // namespace updraft::agent
