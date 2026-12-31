// +--------------------------------------------------------------------------------------------------+
// | File:        CommandInbox.h                                                                      |
// | Description: The commands in the server's answers.                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/CommandIntake.h"
#include "updraft/agent/CommandOrder.h"
#include "updraft/base/Json.h"
#include "updraft/fleet/ApprovedBy.h"
#include "updraft/fleet/Command.h"

#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace updraft::agent
{

class CommandDesk;
class CommandReports;
class CommandResults;
class FleetLink;
class TrustKeeper;
class Voice;

// The commands in the server's answers. Each is checked by CommandIntake (accounts and rights, expiry, serial, target)
// before the desk hands it to whoever obeys it.
class CommandInbox
{
public:
    struct Around
    {
        TrustKeeper& trust;
        Voice& voice;
        FleetLink& link;
        CommandResults& results;
        const CommandDesk& desk;
        const std::unique_ptr<CommandReports>& told;
    };

    struct Host
    {
        std::function<bool()> checking;  // a look at the update source is under way
        std::function<void()> checkSoon; // on the next turn of the loop
    };

    CommandInbox(StateDb& db, const AgentConfig& config, const Around& around, Host host)
        : m_intake(db, config, around.trust),
          m_trust(around.trust),
          m_voice(around.voice),
          m_link(around.link),
          m_results(around.results),
          m_commands(around.desk),
          m_told(around.told),
          m_host(std::move(host))
    {}

    void take(const base::Json& envelopes);
    bool later(const CommandOrder& order); // an install, after the next look at the catalogue, which may be newer
    void settle();                         // that look is over

    const CommandIntake& intake() const { return m_intake; }

private:
    struct LateInstall
    {
        fleet::Command command;
        fleet::ApprovedBy by;
        bool nextCheck = false; // it came during a check, which may have looked too early
    };

    void one(const std::string& envelope);

    CommandIntake m_intake;
    TrustKeeper& m_trust;
    Voice& m_voice;
    FleetLink& m_link;
    CommandResults& m_results;
    const CommandDesk& m_commands;
    const std::unique_ptr<CommandReports>& m_told;
    Host m_host;
    // Signed installs of something not known here yet; a restart loses them, and they are sent again.
    std::vector<LateInstall> m_late;
};

} // namespace updraft::agent
