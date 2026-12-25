#pragma once
#include "updraft/agent/AgentConfig.h"
#include "updraft/agent/Export.h"
#include "updraft/agent/MachineIdentity.h"
#include "updraft/agent/ScriptRunner.h"
#include "updraft/fleet/Command.h"
#include "updraft/fleet/Signers.h"
#include "updraft/io/Scheduler.h"
#include "updraft/io/Timer.h"
#include "updraft/ipc/Protocol.h"

#include <chrono>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace updraft::agent {

// The agent's half of screen sharing, control and macros. The agent cannot see a user's screen, so it checks a signed
// desktop or macro command against the owner's settings and offers it to the tray app, which asks the person and does
// the work. One offer at a time. The tray app's side of the conversation is handle(): deskHello (its state and which
// offer it is busy with, sent every few seconds), deskAnswer, deskSign, deskStarted and deskEnded.
class UPDRAFT_AGENT_EXPORT DeskBroker {
public:
    using Clock = std::chrono::steady_clock;
    static constexpr auto kAnswerWithin = std::chrono::seconds(35);   // the tray app gives the person 30
    static constexpr auto kTrayGone = std::chrono::seconds(15);       // no deskHello for this long, or none from the one that has the session

    struct Options {
        AgentConfig::Desktop config;
        std::string reportUrl;                // the relay must be on the fleet server's host
        std::string machineId;                // hashed, as reports carry it
        const MachineIdentity *identity = nullptr;   // signs each session's handshake; outlives this
        std::vector<std::string> hostGroups;
        std::function<std::string(const std::string &session)> ticket;   // for the relay: it came with the command
    };
    struct Host {
        std::function<void(const std::string &id, const std::string &outcome, const std::string &code)> result;   // final
        std::function<void(const std::string &id, const ScriptChunk &)> chunk;      // one line of output: how it went
        std::function<void(const std::string &level, const std::string &message)> log;   // the machine's history
        std::function<void()> changed;                                              // the tray app should ask again
        // What the tray app checks the command with once more: the accounts that signed it, as a trust file.
        std::function<base::Json(const fleet::SignedBy &by)> trust = [](const fleet::SignedBy &) { return base::Json(base::Json::Object{}); };
        std::function<Clock::time_point()> clock = [] { return Clock::now(); };
        std::function<base::TimePoint()> now = [] { return base::Time::now(); };
    };
    DeskBroker(io::Scheduler &scheduler, Options options, Host host);

    // "" when the command was offered to the tray app, else why not: desktop-off, control-off, macros-off, relay-host,
    // busy, no-tray, no-user, locked, session-unknown, view-unsupported or control-unsupported.
    // `envelope`: the signed command as it came; the tray app verifies it once more and acts on nothing else.
    // `by`: who signed it, as this machine verified it.
    std::string start(const fleet::Command &c, const std::string &envelope = {}, const fleet::SignedBy &by = {});
    ipc::Reply handle(const std::string &method, const base::Json &params);
    bool active() const { return m_offer.has_value(); }

private:
    enum class Stage { Offered, Allowed, Signed };
    struct UPDRAFT_AGENT_EXPORT Offer {
        fleet::Command command;
        std::string envelope;
        fleet::SignedBy by;
        base::Json trust;
        Stage stage = Stage::Offered;
        int minutes = 0;
        Clock::time_point stageAt{};
        Clock::time_point heldAt{};   // when a tray app last said that it has this one
        bool started = false;
        bool macro() const { return command.action == fleet::CommandAction::Macro; }
        std::string what() const;   // "control this screen", for the history
        std::string who() const;    // the owner's name for the key that signed; without a list, the name it claims
    };
    struct Tray {
        Clock::time_point seen{};
        std::string state, view, control;   // view and control: "" = possible, else the reason
    };

    std::string refusal(const fleet::Command &c) const;
    std::string ownerRefusal(const fleet::Command &c) const;
    std::string trayRefusal(const fleet::Command &c) const;
    bool relayIsOurs(const std::string &relay) const;
    bool trayPresent() const;
    void tick();
    void finish(const std::string &outcome, const std::string &code, const std::string &detail = {});
    void note(const std::string &level, const std::string &text);   // history, and the tray app's notification

    ipc::Reply hello(const base::Json &p);
    ipc::Reply answer(const base::Json &p);
    ipc::Reply sign(const base::Json &p);
    ipc::Reply started(const base::Json &p);
    ipc::Reply ended(const base::Json &p);
    bool current(const base::Json &p) const { return m_offer && p["id"].asString() == m_offer->command.id; }
    base::Json offerJson() const;

    Options m_opt;
    Host m_host;
    io::Timer m_timer;
    Tray m_tray;
    std::optional<Offer> m_offer;
    std::vector<std::string> m_notices;   // waiting for the tray app
};

} // namespace updraft::agent
