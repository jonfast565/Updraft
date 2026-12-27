// The agent's side of a terminal command: what the owner's settings refuse, a whole session through a relay, and what
// the history says of it.
#include "AgentRig.h"
#include "support/RootText.h"
#include "support/Test.h"
#include "support/TestUtil.h"
#include "support/Wait.h"
#include "updraft/fleet/CommandBuilder.h"
#include "updraft/fleet/CommandCodec.h"

using namespace updraft;
using namespace updraft::agent;
using base::Json;
using base::Text;
using fleet::CommandAction;

namespace
{

const fleet::ApprovedBy kJon
{
    {
        { "jon", "Jon", std::string(64, '0') }
    }
};

}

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
        const auto done = [&]
        {
            return r.answered;
        };

        REQUIRE(r.waitFor(done));
        REQUIRE(r.seenKey == r.machine.publicKey); // the one it reports with: updraftd fingerprint
        r.v->confirm();
        const auto hasWelcome = [&]
        {
            return r.welcome.has_value();
        };

        REQUIRE_MESSAGE(r.waitFor(hasWelcome), r.said());
        REQUIRE_MESSAGE(r.answers("secretword"), r.said());
        REQUIRE(r.v->input("exit 0\r"));
        const auto hasEnded = [&]
        {
            return !r.broker->active();
        };

        REQUIRE(test::Wait::waitFor(hasEnded, 10000));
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

        const auto archive = [](Json& j)
        {
            j.set("machines", Json(Json::Array{}).push(std::string(64, 'a')).push(std::string(64, 'b')));
        };

        refused(archive, "exactly one machine");
        const auto askForAll = [](Json& j)
        {
            j.set("all", true);
        };

        refused(askForAll, "exactly one machine");
        const auto setDesktopAction = [](Json& j)
        {
            j.set("action", "desktop");
        };

        refused(setDesktopAction, "desktop needs its grant");
        const auto setCheckAction = [](Json& j)
        {
            j.set("action", "check-now");
        };

        refused(setCheckAction, "belongs to the terminal action");
        const auto addScope = [](Json& j)
        {
            Json t = j["terminal"];
            j.set("terminal", t.set("scope", "control"));
        };

        refused(addScope, "unknown field");
        const auto setTooManyMinutes = [](Json& j)
        {
            Json t = j["terminal"];
            j.set("terminal", t.set("minutes", fleet::SessionGrant::kMaxMinutes + 1));
        };

        refused(setTooManyMinutes, "terminal.minutes");
        const auto setPlainRelay = [](Json& j)
        {
            Json t = j["terminal"];
            j.set("terminal", t.set("relay", "ws://fleet.example.com"));
        };

        refused(setPlainRelay, "terminal.relay");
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
