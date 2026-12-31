// The agent's side of a terminal command: what the owner's settings refuse, a whole session through a relay, and what
// the history says of it.
#include "AgentRig.h"
#include "support/RootText.h"
#include "support/Test.h"
#include "support/TestUtil.h"
#include "support/Wait.h"
#include "updraft/agent_config/AgentConfig.h"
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
        AgentRig rig;
        rig.twoPeople = true;

        UPDRAFT_COMPARE(rig.answer(), std::string("cosign"));
    }

    void aSessionFromCommandToHistory()
    {
        AgentRig rig;

        UPDRAFT_COMPARE(rig.answer(kJon), std::string());
        UPDRAFT_COMPARE(rig.broker->start(rig.command(), kJon), std::string("busy"));
        rig.viewer.expectedKey.clear();
        rig.startViewer();

        const auto done = [&]
        {
            return rig.answered;
        };

        REQUIRE(rig.waitFor(done));
        REQUIRE(rig.seenKey == rig.machine.publicKey); // the one it reports with: updraftd fingerprint
        rig.v->confirm();

        const auto hasWelcome = [&]
        {
            return rig.welcome.has_value();
        };

        REQUIRE_MESSAGE(rig.waitFor(hasWelcome), rig.said());
        REQUIRE_MESSAGE(rig.answers("secretword"), rig.said());
        REQUIRE(rig.v->input("exit 0\r"));

        const auto hasEnded = [&]
        {
            return !rig.broker->active();
        };

        REQUIRE(test::Wait::waitFor(hasEnded, 10000));
        UPDRAFT_COMPARE(rig.results.size(), std::size_t(1));
        UPDRAFT_COMPARE(rig.results.begin()->second, std::string("applied/"));
        REQUIRE_MESSAGE(Text::contains(rig.history, "opened one"), rig.history);
        REQUIRE_MESSAGE(Text::contains(rig.history, "the shell ended with code 0"), rig.history);
        UPDRAFT_COMPARE(rig.notices,
                        std::string("Jon opened a terminal on this computer\nThe terminal of Jon has ended\n"));
        REQUIRE(!Text::contains(rig.history, "secretword")); // how much, never what
    }

    void theCommandIsForOneMachineAndWhole()
    {
        AgentRig rig;
        const std::string good = fleet::CommandCodec::encode(rig.command());
        std::string why;

        REQUIRE_MESSAGE(fleet::CommandCodec::decode(good, &why), why);

        const auto refused = [&](auto change, const std::string& words)
        {
            Json parsed = *Json::parse(good);

            change(parsed);
            REQUIRE(!fleet::CommandCodec::decode(parsed.dump(), &why));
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
            Json terminal = j["terminal"];

            j.set("terminal", terminal.set("scope", "control"));
        };

        refused(addScope, "unknown field");

        const auto setTooManyMinutes = [](Json& j)
        {
            Json terminal = j["terminal"];

            j.set("terminal", terminal.set("minutes", fleet::SessionGrant::kMaxMinutes + 1));
        };

        refused(setTooManyMinutes, "terminal.minutes");

        const auto setPlainRelay = [](Json& j)
        {
            Json terminal = j["terminal"];

            j.set("terminal", terminal.set("relay", "ws://fleet.example.com"));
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
