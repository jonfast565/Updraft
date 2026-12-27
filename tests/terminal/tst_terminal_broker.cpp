// The agent's side of a terminal command: what the owner's settings refuse, a whole session through a relay, and what the
// history says of it.
#include "RootText.h"
#include "updraft/agent/TerminalBroker.h"
#include "updraft/fleet/CommandBuilder.h"

#include "../support/Joined.h"
#include "Test.h"
#include "TerminalRig.h"
#include "TestLoop.h"
#include "TestUtil.h"

#include <map>

using namespace termtest;
using namespace updraft::agent;
using base::Json;
using base::Text;
using fleet::Command;
using fleet::CommandAction;

namespace
{

const fleet::ApprovedBy kJon
{
    {
        { "jon", "Jon", std::string(64, '0') }
    }
};

struct AgentRig : Rig
{
    std::map<std::string, std::string> results;
    std::string history, notices;
    AgentConfig::Terminal config
    {
        true,
        60,
        {}
    };
    bool twoPeople = false;
    std::string reportUrl = "http://127.0.0.1:1/v1/report";
    std::unique_ptr<MachineIdentity> me;
    std::unique_ptr<TerminalBroker> broker;

    AgentRig() { config.shell = Shells::forAgent(home.path()); }

    void make(bool canJoin = true)
    {
        TerminalBroker::Options o
        {
            config,
            reportUrl,
            machineId,
            (me = test::Joined::in(home.filePath("state"), machineId, machine)).get(),
            [](const std::string& s)
            {
                return fleet::RelayTicket::agent("report", s);
            },
            [this]
            {
                return twoPeople;
            }
        };

        if (canJoin)
        {
            o.connect = [this](const std::string&, const std::string&, const std::string& ticket)
            {
                REQUIRE(ticket == fleet::RelayTicket::agent("report", session));
                return link(true);
            };
        }

        TerminalBroker::Host h;
        h.result = [this](const std::string& id, const std::string& outcome, const std::string& code)
        {
            results[id] = outcome + "/" + code;
        };

        h.chunk = [this](const std::string&, const ScriptChunk& c)
        {
            history += c.data;
        };

        h.log = [this](const std::string&, const std::string& m)
        {
            history += m + "\n";
        };

        h.notice = [this](const std::string& t)
        {
            notices += t + "\n";
        };

        broker = std::make_unique<TerminalBroker>(test::TestLoop::loop(), std::move(o), std::move(h));
    }

    Command command() const
    {
        fleet::TerminalGrant g;
        g.session = session;
        g.viewerKey = viewer.keys.publicKey;
        g.relay = relay->scheme() + "://127.0.0.1:" + std::to_string(relay->port());
        const auto built = fleet::CommandBuilder::buildTerminal(g, machineId, base::Time::now(), 0, 10);
        REQUIRE_MESSAGE(built.command, built.error);
        fleet::Command c = *built.command;
        c.account = "jon";
        return c;
    }

    std::string answer(const fleet::ApprovedBy& by = {})
    {
        make();
        return broker->start(command(), by);
    }
};

} // namespace

class TstTerminalBroker
{
public:
    void ownersSettingsDecide()
    {
        AgentRig off;
        off.config = {};
        UPDRAFT_COMPARE(off.answer(), std::string("terminal-off"));
        AgentRig elsewhere;
        elsewhere.reportUrl = "https://fleet.example.com/";
        UPDRAFT_COMPARE(elsewhere.answer(), std::string("relay-host"));
        AgentRig noShell;
        noShell.config.shell = noShell.home.filePath("none");
        UPDRAFT_COMPARE(noShell.answer(), std::string("no-shell"));
        AgentRig alone;
        alone.make(false);
        UPDRAFT_COMPARE(alone.broker->start(alone.command(), {}), std::string("unsupported"));
        REQUIRE_MESSAGE(Text::contains(off.history, "an unknown approver asked for one: refused (terminal-off)"),
                        off.history);
    }

    // A shell for one person would get around what the owner wants two people for.
    void notWhereAnythingNeedsTwoPeople()
    {
        AgentRig r;
        r.twoPeople = true;
        UPDRAFT_COMPARE(r.answer(), std::string("cosign"));
    }

    void aSessionFromCommandToHistory()
    {
        AgentRig r;
        UPDRAFT_COMPARE(r.answer(kJon), std::string());
        UPDRAFT_COMPARE(r.broker->start(r.command(), kJon), std::string("busy"));
        r.viewer.expectedKey.clear();
        r.startViewer();
        REQUIRE(r.waitFor(
            [&]
            {
                return r.answered;
            }));
        REQUIRE(r.seenKey == r.machine.publicKey); // the one it reports with: updraftd fingerprint
        r.v->confirm();
        REQUIRE_MESSAGE(r.waitFor(
                            [&]
                            {
                                return r.welcome.has_value();
                            }),
                        r.said());
        REQUIRE_MESSAGE(r.answers("secretword"), r.said());
        REQUIRE(r.v->input("exit 0\r"));
        REQUIRE(test::Wait::waitFor(
            [&]
            {
                return !r.broker->active();
            },
            10000));
        UPDRAFT_COMPARE(r.results.size(), std::size_t(1));
        UPDRAFT_COMPARE(r.results.begin()->second, std::string("applied/"));
        REQUIRE_MESSAGE(Text::contains(r.history, "opened one"), r.history);
        REQUIRE_MESSAGE(Text::contains(r.history, "the shell ended with code 0"), r.history);
        UPDRAFT_COMPARE(r.notices,
                        std::string("Jon opened a terminal on this computer\nThe terminal of Jon has ended\n"));
        REQUIRE(!Text::contains(r.history, "secretword")); // how much, never what
    }

    void theCommandIsForOneMachineAndWhole()
    {
        AgentRig r;
        const std::string good = fleet::CommandCodec::encode(r.command());
        std::string why;
        REQUIRE_MESSAGE(fleet::CommandCodec::decode(good, &why), why);
        const auto refused = [&](auto change, const std::string& words)
        {
            Json j = *Json::parse(good);
            change(j);
            REQUIRE(!fleet::CommandCodec::decode(j.dump(), &why));
            REQUIRE_MESSAGE(Text::contains(why, words), why);
        };

        refused(
            [](Json& j)
            {
                j.set("machines", Json(Json::Array{}).push(std::string(64, 'a')).push(std::string(64, 'b')));
            },
            "exactly one machine");
        refused(
            [](Json& j)
            {
                j.set("all", true);
            },
            "exactly one machine");
        refused(
            [](Json& j)
            {
                j.set("action", "desktop");
            },
            "desktop needs its grant");
        refused(
            [](Json& j)
            {
                j.set("action", "check-now");
            },
            "belongs to the terminal action");
        refused(
            [](Json& j)
            {
                Json t = j["terminal"];
                j.set("terminal", t.set("scope", "control"));
            },
            "unknown field");
        refused(
            [](Json& j)
            {
                Json t = j["terminal"];
                j.set("terminal", t.set("minutes", fleet::SessionGrant::kMaxMinutes + 1));
            },
            "terminal.minutes");
        refused(
            [](Json& j)
            {
                Json t = j["terminal"];
                j.set("terminal", t.set("relay", "ws://fleet.example.com"));
            },
            "terminal.relay");
        REQUIRE(!fleet::CommandBuilder::build(CommandAction::Terminal, {}, {}, { true, {}, {} }, false,
                                              base::Time::now(), 0)
                     .command);
    }

    void settingsAreRead()
    {
        const auto read = [](const std::string& t, std::string* why)
        {
            return AgentConfig::fromJson(R"({"policy_repo":"a/b","root_certificate":")" UPDRAFT_TEST_ROOT
                                         R"(","products":[],"terminal":)" +
                                             t + "}",
                                         why);
        };

        std::string why;
        const auto none = read("{}", &why);
        REQUIRE_MESSAGE(none, why);
        REQUIRE((!none->terminal.enabled && none->terminal.maxMinutes == 60 && none->terminal.shell.empty()));
        const auto on = read(R"({"enabled":true,"max_minutes":5})", &why);
        REQUIRE((on && on->terminal.enabled && on->terminal.maxMinutes == 5));
        REQUIRE(!read(R"({"enabled":true,"max_minutes":0})", &why));
        REQUIRE(!read(R"({"enabled":true,"shell":"bash"})", &why));
        REQUIRE_MESSAGE(Text::contains(why, "terminal.shell"), why);
    }
};

UPDRAFT_CASE(TstTerminalBroker, ownersSettingsDecide)
UPDRAFT_CASE(TstTerminalBroker, notWhereAnythingNeedsTwoPeople)
UPDRAFT_CASE(TstTerminalBroker, aSessionFromCommandToHistory)
UPDRAFT_CASE(TstTerminalBroker, theCommandIsForOneMachineAndWhole)
UPDRAFT_CASE(TstTerminalBroker, settingsAreRead)
