#include "CommandInbox.h"

#include "updraft/agent/CommandDesk.h"
#include "updraft/agent_run/CommandReports.h"

#include "CommandResults.h"
#include "FleetLink.h"
#include "updraft/agent/CommandOrder.h"
#include "updraft/agent/CommandResult.h"
#include "updraft/base/Json.h"
#include "updraft/base/Time.h"
#include "updraft/fleet/CommandCodec.h"

#include <utility>

namespace updraft::agent
{

void CommandInbox::take(const base::Json& envelopes)
{
    if (!m_intake.readable() && envelopes.size() > 0)
    {
        m_voice.log("error", {},
                    "ignored " + std::to_string(envelopes.size()) +
                        " command(s): the last command serial in the state database is unreadable");
        return;
    }

    // Nobody's signature can count yet. They are not refused: the server hands them out again once the trust file is
    // here.
    if (!m_trust.trust().file() && m_trust.trust().problem().empty())
    {
        return;
    }

    for (std::size_t i = 0; i < envelopes.size(); ++i)
    {
        one(envelopes[i].dump());
    }
}

void CommandInbox::one(const std::string& envelope)
{
    auto taken = m_intake.take(envelope, base::Time::now());

    if (taken.notForThisMachine)
    {
        return;
    }

    if (!taken.command)
    {
        m_voice.record("warn", {}, "ignored a command: " + taken.error);

        if (const auto refusal = m_intake.refusal(taken, envelope, base::Time::now()))
        {
            m_link.queue(*refusal);
        }

        return;
    }

    std::string why;
    if (const std::string code = m_told->secrecy().open(&*taken.command, &why); !code.empty())
    {
        m_voice.record("warn", {},
                       "command " + taken.command->id + " (" + fleet::CommandCodec::actionName(taken.command->action) +
                           "): refused (" + code + ")" + (why.empty() ? "" : ": " + why));
        m_results.tell(taken.command->id, "refused", code, taken.approvedBy);
        m_link.flushSoon();
        return;
    }

    const auto result = m_commands.runVerified(taken, envelope);

    m_voice.record("info", taken.command->product,
                   "command " + taken.command->id + " (" + fleet::CommandCodec::actionName(taken.command->action) +
                       ")" + " approved by " + taken.approvedBy.describe() + ": " + result.outcome);
    m_results.tell(taken.command->id, result.outcome, result.code, taken.approvedBy);
    m_link.flushSoon();
}

bool CommandInbox::later(const CommandOrder& order)
{
    constexpr std::size_t kMost = 32;
    if (m_late.size() >= kMost)
    {
        return false;
    }

    m_late.push_back({ order.command, order.by, m_host.checking() });

    m_host.checkSoon();
    return true;
}

// Signed installs of something this machine did not know when they came.
void CommandInbox::settle()
{
    std::vector<LateInstall> now;
    std::vector<LateInstall> later;

    for (LateInstall& l : m_late)
    {
        (std::exchange(l.nextCheck, false) ? later : now).push_back(std::move(l));
    }

    m_late = std::move(later);

    if (!m_late.empty())
    {
        m_host.checkSoon();
    }

    for (const LateInstall& l : now)
    {
        const bool late = base::Time::now() >= l.command.expires;
        const auto result = late ? CommandResult::refused("expired") : m_commands.run({ l.command, l.by, {}, false });

        m_voice.record("info", l.command.product,
                       "command " + l.command.id + " (install), after a look at the catalogue: " + result.outcome +
                           (result.code.empty() ? "" : " (" + result.code + ")"));
        m_results.tell(l.command.id, result.outcome, result.code, l.by);

        m_link.flushSoon();
    }
}

} // namespace updraft::agent
