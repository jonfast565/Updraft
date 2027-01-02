// +--------------------------------------------------------------------------------------------------+
// | File:        Desk.h                                                                              |
// | Description: A signed desktop command, from the settings that allow it to the end of the         |
// |              session: what DeskBroker and the tray app are for the agent.                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/fleet/CommandContext.h"
#include "updraft/fleet/CommandSigner.h"
#include "updraft/fleet/CommandVerifier.h"
#include "updraft/fleet/SentCommand.h"
#include "updraft/fleet/SerialsJson.h"
#include "updraft/fleet/VerifiedCommand.h"
#include "updraft/legacy/Config.h"
#include "updraft/legacy/DeskLink.h"
#include "updraft/legacy/Export.h"
#include "updraft/legacy/Host.h"
#include "updraft/legacy/Screen.h"
#include "updraft/legacy/State.h"
#include "updraft/sealed/Handshake.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

namespace updraft::legacy
{

class DeskSession;

// A signed desktop command, from the settings that allow it to the end of the session: what DeskBroker and the tray app
// are for the agent. Nothing else runs here meanwhile, but for the system and all other programs, whenever Screen::idle
// lets them.
class UPDRAFT_LEGACY_EXPORT Desk
{
public:
    // One request to the relay's machine side of `session`, sealed for the fleet's server: Membership::relay.
    using Relay =
        std::function<std::string(const std::string& session, const base::Json& body, int* status, base::Json* answer)>;

    // The same as a connection that stays open; null where that can't be.
    using Open = std::function<std::unique_ptr<DeskWire>(const std::string& session, const std::string& link,
                                                         const std::string& ticket)>;

    struct Way
    {
        Relay relay;
        Open open;
    };

    struct End
    {
        std::string outcome;
        std::string code;
        std::string detail;
    }; // `detail`: for the history here and there, never what was typed

    // `signing`: seconds this computer needed for its last signature. Every request of a session has one, and the
    // viewer takes 12 seconds of silence for the end.
    Desk(Host& host, const Config::Desktop& config, const State& state, std::string machine, std::int64_t signing = 0)
        : m_host(host),
          m_config(config),
          m_state(state),
          m_machine(std::move(machine)),
          m_signing(signing)
    {}

    End run(const fleet::Command& command, const fleet::ApprovedBy& by, const std::string& ticket, const Way& way);

    // This computer's key pair for one session. No random number of an old system is good enough for one, so it is
    // worked out from the computer's own secret and what only this session has. `counter`: of the last request, so not
    // even a computer that was put back to an earlier day has the same twice. It has no forward secrecy: who gets the
    // secret later can open what was recorded.
    struct Seed
    {
        std::string_view secret;
        std::string_view session;
        std::string_view account;
        std::string_view viewerKey;
        std::int64_t serial = 0;
        std::int64_t counter = 0;
    };

    static sealed::Handshake::KeyPair keysFor(const Seed& s);

private:
    static constexpr int kNap = 30;               // milliseconds between two looks at an open connection
    static constexpr std::uint64_t kLost = 12000; // without an answer from the relay
    static constexpr std::int64_t kTooSlow = 8;   // seconds for a signature

    std::string refusal(const fleet::Command& c) const;
    std::string whyNoControl(const fleet::Command& c) const; // a session that only sees; "" = it may be taken
    // The person here: "" = they allowed it, maybe only to see.
    std::string asked(const fleet::Command& c, const fleet::ApprovedBy& by);
    // Why there is no session, before anything is made for one.
    std::optional<End> turnedAway(const fleet::Command& c, const fleet::ApprovedBy& by, const std::string& ticket);
    static std::string what(bool control);
    void serve(DeskSession& session, DeskLink& link, const Screen::Banner& banner);

    Host& m_host;
    const Config::Desktop& m_config;
    const State& m_state;
    std::string m_machine;
    std::int64_t m_signing;
    std::string m_whyNot; // control can't be taken in this session
};

} // namespace updraft::legacy
