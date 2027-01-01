// +--------------------------------------------------------------------------------------------------+
// | File:        DeskBroker.h                                                                        |
// | Description: The agent's half of screen sharing, control and macros.                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent_config/DesktopConfig.h"
#include "updraft/agent_config/MachineIdentity.h"
#include "updraft/agent_run/ScriptChunk.h"
#include "updraft/agent_sessions/Export.h"
#include "updraft/fleet/Abilities.h"
#include "updraft/fleet/ApprovedBy.h"
#include "updraft/fleet/Command.h"
#include "updraft/fleet/CommandAction.h"
#include "updraft/io/Scheduler.h"
#include "updraft/io/Timer.h"
#include "updraft/ipc/Reply.h"

#include <chrono>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace updraft::agent
{

// The agent's half of screen sharing, control and macros. The agent cannot see a user's screen, so it checks a signed
// desktop or macro command against the owner's settings and offers it to the tray app, which asks the person and does
// the work. One offer at a time. The tray app's side of the conversation is handle(): deskHello (its state and which
// offer it is busy with, sent every few seconds), deskAnswer, deskSign, deskStarted, deskNow (the viewer took control
// or gave it back) and deskEnded. When no tray app is
// there, the agent opens one for the person at the screen and offers the command once it has said hello.
// On a machine whose owner allows sessions without anybody there (`unattended`), a session goes to a helper instead,
// which the agent starts for it alone (SessionHelper). It speaks the same words, each with the pass it was started
// with, and nobody else gets that offer: the tray app is only told what to put on its banner, and may ask for the end.
class UPDRAFT_AGENT_SESSIONS_EXPORT DeskBroker
{
public:
    using Clock = std::chrono::steady_clock;
    static constexpr auto kAnswerWithin = std::chrono::seconds(35); // the tray app gives the person 30
    static constexpr auto kOpensWithin =
        std::chrono::seconds(30); // a tray app the agent started; a first start can take a while
    static constexpr auto kTrayGone =
        std::chrono::seconds(15); // no deskHello for this long, or none from the one that has the session

    struct Options
    {
        DesktopConfig config;
        std::string reportUrl;                     // the relay must be on the fleet server's host
        std::string machineId;                     // hashed, as reports carry it
        const MachineIdentity* identity = nullptr; // signs each session's handshake; outlives this
        std::vector<std::string> hostGroups;
        std::function<std::string(const std::string& session)> ticket; // for the relay: it came with the command
    };

    struct Host
    {
        std::function<void(const std::string& id, const std::string& outcome, const std::string& code)> result; // final
        std::function<void(const std::string& id, const ScriptChunk&)> chunk; // one line of output: how it went
        std::function<void(const std::string& level, const std::string& message)> log; // the machine's history
        std::function<void()> changed;                                                 // the tray app should ask again
        // What the tray app checks the command with once more: the accounts that signed it, as a trust file.
        std::function<base::Json(const fleet::ApprovedBy& by)> trust = [](const fleet::ApprovedBy&)
        {
            return base::Json(base::Json::Object{});
        };
        std::function<void()> able = [] {}; // what describe() says is different now
        std::function<bool()> window = []
        {
            return true;
        }; // the tray app is installed beside the agent
        std::function<bool()> nobody = []
        {
            return false;
        }; // for sure logged in at the screen: then no tray app can be there
        std::function<std::string()> openApp = []
        {
            return std::string("not here");
        }; // starts the tray app at the screen; "" or why not
        std::function<std::string(const std::string& pass)> openHelper; // empty: this agent can't have one
        std::function<std::string()> attention = []
        {
            return std::string("not here");
        }; // presses Ctrl+Alt+Del; "" or why not
        std::function<void()> lockScreen = [] {}; // a session signed in or unlocked, and is over
        std::function<Clock::time_point()> clock = []
        {
            return Clock::now();
        };
        std::function<base::TimePoint()> now = []
        {
            return base::Time::now();
        };
    };

    DeskBroker(io::Scheduler& scheduler, Options options, Host host);

    // A session that may not control goes on without: the viewer is told why. That is no reason to refuse it.
    // "" when the command was offered to the tray app, else why not: desktop-off, macros-off, relay-host, busy,
    // no-tray, no-user, locked, session-unknown, view-unsupported, control-unsupported or no-permission.
    // `envelope`: the signed command as it came; the tray app verifies it once more and acts on nothing else.
    // `by`: who signed it, as this machine verified it.
    std::string start(const fleet::Command& c, const std::string& envelope = {}, const fleet::ApprovedBy& by = {});
    ipc::Reply handle(const std::string& method, const base::Json& params);

    void describe(fleet::Abilities* out) const; // adds what the screen here can't do, whatever its owner allows

    bool active() const { return m_offer.has_value(); }

private:
    enum class Stage
    {
        Opening,
        Offered,
        Allowed,
        Signed
    };

    struct UPDRAFT_AGENT_SESSIONS_EXPORT Offer
    {
        fleet::Command command;
        std::string envelope;
        fleet::ApprovedBy by;
        base::Json trust;
        Stage stage = Stage::Offered;
        int minutes = 0;
        Clock::time_point stageAt{};
        Clock::time_point heldAt{}; // when a tray app last said that it has this one
        bool started = false;
        // whether the viewer may take control, if not why (as it is told), and whether it has it now
        bool control = false;
        std::string whyNotControl;
        bool controls = false;
        bool onlySeeing = false; // all that the person there allowed

        // Which of it is on now.
        struct Sound
        {
            bool hears = false;
            bool listens = false; // to the microphone
            bool speaks = false;
            bool operator==(const Sound&) const = default;
        };

        Sound sound;
        std::string pass; // the helper's; empty: the tray app does it
        std::string code; // for the banner
                          // shut: locked, or nobody signed in
        bool wasShut = false;
        bool opened = false;
        bool endWanted = false;

        bool helper() const { return !pass.empty(); }

        bool macro() const { return command.action == fleet::CommandAction::Macro; }

        std::string what() const; // "control this screen", for the history
        std::string who() const;  // the owner's name for the key that signed; without a list, the name it claims
    };

    struct Tray
    {
        Clock::time_point seen{};
        // view and control: "" = possible, else the reason
        std::string state;
        std::string view;
        std::string control;
    };

    static std::int64_t count(const base::Json& p, const char* key);

    std::string refusal(const fleet::Command& c) const;
    std::string open(Offer* o);          // starts who has to do it; "" or why not
    void look(const std::string& state); // the helper's word on the screen: whether it has to be locked afterwards
    bool unattended(const fleet::Command& c) const;
    std::string ownerRefusal(const fleet::Command& c) const;
    bool offer(); // to the tray app that is there now; false: it can't, and the command has ended
    std::string trayRefusal(const fleet::Command& c) const;
    std::string helperRefusal() const;
    void narrow(); // whether the offer's viewer may take control
    static std::string lacks(const std::string& why, const char* unsupported);
    bool relayIsOurs(const std::string& relay) const;
    bool present(const Tray& t) const;

    const Tray& worker() const { return m_offer && m_offer->helper() ? m_helper : m_tray; }

    void tick();
    void finish(const std::string& outcome, const std::string& code, const std::string& detail = {});
    void note(const std::string& level, const std::string& text); // history, and the tray app's notification

    ipc::Reply hello(const base::Json& p);
    ipc::Reply answer(const base::Json& p);
    ipc::Reply sign(const base::Json& p);
    ipc::Reply started(const base::Json& p);
    bool maySound(const Offer::Sound& sound) const;
    ipc::Reply now(const base::Json& p);
    ipc::Reply end(const base::Json& p);
    ipc::Reply attention(const base::Json& p);
    ipc::Reply ended(const base::Json& p);

    // The session's own worker, and not someone else at the socket.
    bool current(const base::Json& p) const
    {
        return m_offer && p["id"].asString() == m_offer->command.id && p["helper"].asString() == m_offer->pass;
    }

    base::Json offerJson() const;
    base::Json sharingJson() const;

    Options m_opt;
    Host m_host;
    io::Timer m_timer;
    Tray m_tray;
    Tray m_helper;
    std::optional<Offer> m_offer;
    std::vector<std::string> m_notices; // waiting for the tray app
};

} // namespace updraft::agent
