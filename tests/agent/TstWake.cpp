// report.live: the line an agent keeps open so that it hears of a command at once. What it does with a wake against a
// scripted server, the fleet server's side with plain polls, then both together on each transport (tst_live has the
// line).
#include "AgentFixture.h"
#include "Fixture.h"
#include "support/Fetch.h"
#include "support/RootText.h"
#include "TestEngine.h"
#include "updraft/agent_config/AgentConfig.h"
#include "updraft/agent_config/WakeLine.h"
#include "updraft/base/Crypto.h"
#include "updraft/fleet/CommandContext.h"
#include "updraft/fleet/CommandSigner.h"
#include "updraft/fleet/CommandVerifier.h"
#include "updraft/fleet/SentCommand.h"
#include "updraft/fleet/SerialsJson.h"
#include "updraft/fleet/VerifiedCommand.h"
#include "WakeAgent.h"
#include "WakeServer.h"

#include <future>

using namespace updraft;
using namespace updraft::agent;
using namespace agenttest;
using base::Json;
using std::chrono::milliseconds;

namespace
{

const std::string kMachine(32, 'a');
const std::string kOther(32, 'b');

bool ready(std::future<test::Fetch::Answer>& f, int ms)
{
    return f.wait_for(milliseconds(ms)) == std::future_status::ready;
}

bool saysWake(const test::Fetch::Answer& a)
{
    return a.status == 200 && !(*Json::parse(a.body))["topics"]["commands"].asString().empty();
}

}

class TstWake
{
public:
    void theAddressComesFromTheReports()
    {
        UPDRAFT_COMPARE(WakeLine::urlFor("https://f.example.com:8444/v1/report"),
                        std::string("https://f.example.com:8444/v1/live"));
        UPDRAFT_COMPARE(WakeLine::urlFor("https://f.example.com/fleet/v1/report"),
                        std::string("https://f.example.com/fleet/v1/live"));
        UPDRAFT_COMPARE(WakeLine::urlFor("https://f.example.com/r"), std::string());

        const auto config = [](const std::string& report)
        {
            std::string why;
            const auto readConfig = AgentConfig::fromJson(
                R"({"policy_repo":"a/b","root_certificate":")" UPDRAFT_TEST_ROOT R"(","report":{)" + report + "}}",
                &why);

            return readConfig ? std::string(readConfig->report.live ? "live" : "off") : why;
        };

        UPDRAFT_COMPARE(config(R"("url":"https://f.example.com/v1/report","commands":true)"), std::string("off"));
        UPDRAFT_COMPARE(config(R"("url":"https://f.example.com/v1/report","commands":true,"live":true)"),
                        std::string("live"));
        REQUIRE(
            base::Text::contains(config(R"("url":"https://f.example.com/v1/report","live":true)"), "report.commands"));
        REQUIRE(base::Text::contains(config(R"("url":"https://f.example.com/r","commands":true,"live":true)"),
                                     "/v1/report"));
    }

    void theOwnerSaysWhichTransports()
    {
        const auto read = [](const std::string& live)
        {
            std::string why;
            const auto config =
                AgentConfig::fromJson(R"({"policy_repo":"a/b","root_certificate":")" UPDRAFT_TEST_ROOT
                                      R"(","report":{"url":"https://f.example.com/v1/report","commands":true,"live":)" +
                                          live + "}}",
                                      &why);

            return config ? std::to_string(config->report.live) + std::to_string(config->report.liveTransports.size())
                          : why;
        };

        UPDRAFT_COMPARE(read("true"), std::string("13"));
        UPDRAFT_COMPARE(read(R"(["poll"])"), std::string("11"));
        UPDRAFT_COMPARE(read("[]"), std::string("00"));
        REQUIRE(base::Text::contains(read(R"(["pigeon"])"), "report.live"));
        REQUIRE(base::Text::contains(read("1"), "report.live"));
    }

    void aWakeMakesOneReport()
    {
        WakeAgent agent;

        agent.line->start();
        UPDRAFT_COMPARE(agent.asked(), std::size_t(1));
        UPDRAFT_COMPARE(agent.http->asked[0].header("Authorization"),
                        "POST http://127.0.0.1/v1/live " +
                            std::to_string(agent.http->asked[0].body.size())); // made for this request
        agent.line->reported(true); // an ordinary report meanwhile changes nothing
        agent.tell();
        agent.run(30);
        UPDRAFT_COMPARE(agent.wakes, 1);
        agent.run(250);
        agent.tell(); // another command while that report is under way
        agent.run(250);
        UPDRAFT_COMPARE(agent.wakes, 1);
        agent.serial = 7; // it brought a command
        agent.line->reported(true);
        agent.run(30);
        UPDRAFT_COMPARE(agent.wakes, 2);
        agent.serial = 8;
        agent.line->reported(true);
        agent.run(30);
        UPDRAFT_COMPARE(agent.wakes, 2);
        REQUIRE(
            base::Text::contains(agent.http->asked.back().body, R"("commands":"2")")); // it says what it was told last
    }

    // A report that did not get through is made again: the server will not say it twice.
    void aFailedReportIsRepeated()
    {
        WakeAgent agent;

        agent.line->start();
        agent.tell();
        agent.run(20);
        agent.line->reported(false);
        agent.run(90);
        UPDRAFT_COMPARE(agent.wakes, 2);
    }

    // Only word of updates asks for a check, and only until a report after it got through.
    void wordOfUpdatesAsksForACheck()
    {
        WakeAgent agent;

        agent.line->start();
        agent.tell("updates");
        agent.run(20);
        UPDRAFT_COMPARE(agent.checks, 1);
        agent.line->reported(false);
        agent.run(90);
        UPDRAFT_COMPARE(agent.checks, 2);
        agent.serial = 1;
        agent.line->reported(true);
        agent.run(20);
        agent.run(250); // the next request is out
        agent.tell("trust");
        agent.run(120);
        UPDRAFT_COMPARE(agent.wakes, 3);
        UPDRAFT_COMPARE(agent.checks, 2);
    }

    // A server that always has news (or a command this agent cannot take) must not make it spin.
    void aWakeWithNothingNewBacksOff()
    {
        WakeAgent agent;

        agent.line->start();

        const auto until = std::chrono::steady_clock::now() + milliseconds(1200);
        std::size_t answered = 0;
        int reported = 0;
        while (std::chrono::steady_clock::now() < until)
        {
            if (agent.asked() > answered)
            {
                answered = agent.asked();
                agent.tell();
            }

            agent.run(2);

            if (agent.wakes > reported)
            {
                reported = agent.wakes;
                agent.line->reported(true);
            }
        }

        REQUIRE_MESSAGE((agent.wakes >= 2 && agent.wakes <= 9), agent.wakes);
    }

    void theServerHoldsUntilACommandIsForThatMachine()
    {
        WakeServer server;
        auto mine = server.wait(WakeServer::asks(kMachine));

        REQUIRE(!ready(mine, 0));
        server.push(WakeServer::command(5, kOther));
        REQUIRE(!ready(mine, 300));

        const auto began = std::chrono::steady_clock::now();

        server.push(WakeServer::command(6, kMachine));
        REQUIRE(ready(mine, 3000));
        REQUIRE(std::chrono::steady_clock::now() - began < std::chrono::seconds(2));

        const auto otherMine = mine.get();

        REQUIRE_MESSAGE(saysWake(otherMine), otherMine.body);
        REQUIRE(!base::Text::contains(otherMine.body, "cmd-6")); // it says nothing about the command

        auto late = server.wait(WakeServer::asks(kMachine)); // queued before it asked

        REQUIRE((ready(late, 3000) && saysWake(late.get())));

        auto seen = server.wait(WakeServer::asks(kMachine, Json().set(server.key.id(), 6)), 1000);

        REQUIRE(!ready(seen, 300));
        UPDRAFT_COMPARE(seen.get().status, 0); // held until the client gave up
    }

    // Another policy is told to the machines whose products it changes, and not to one that has it already.
    void theServerTellsWhomAnUpdateConcerns()
    {
        test::TempDir dir;

        const auto publish = [&](int serial, const char* acme, const char* other)
        {
            REQUIRE(base::Fs::writeFileAtomic(
                dir.filePath("channels.json"),
                Json().set("serial", serial).set("products", Json().set("acme", acme).set("other", other)).dump()));
        };

        publish(1, "1.0", "1.0");

        WakeServer server(dir.path());

        for (const auto& [machine, product] : { std::pair{ kMachine, "acme" }, { kOther, "other" } })
        {
            const Json state =
                Json()
                    .set("type", "state")
                    .set("machine", machine)
                    .set("platform", "x")
                    .set("agent", "1.0.0")
                    .set("products", Json::Array{ Json().set("product", product).set("installed", "1.0.0") });

            UPDRAFT_COMPARE(test::Fetch::run("POST", server.url() + "/v1/report", "",
                                             Json().set("reports", Json::Array{ state }).dump())
                                .status,
                            200);
        }

        const auto asks = [](const std::string& machine, int policy, const std::string& told = {})
        {
            return WakeServer::asks(machine)
                .set("updates_seen", Json().set("policy", policy).set("catalog", -1))
                .set("topics", Json().set("updates", told));
        };

        const auto told = [](const test::Fetch::Answer& a)
        {
            return (*Json::parse(a.body))["topics"]["updates"].asString();
        };

        auto mine = server.wait(asks(kMachine, 1));
        auto other = server.wait(asks(kOther, 1), 2500);

        REQUIRE((!ready(mine, 300) && !ready(other, 0)));
        publish(2, "2.0", "1.0");
        server.server.lookForUpdates();
        REQUIRE(ready(mine, 3000));

        const std::string mark = told(mine.get());

        UPDRAFT_COMPARE(mark, std::string("p2c"));
        REQUIRE(!ready(other, 300));

        // told already; has it already
        auto again = server.wait(asks(kMachine, 1, mark), 1000);
        auto done = server.wait(asks(kOther, 2), 1000);

        REQUIRE((!ready(again, 300) && !ready(done, 0)));

        auto unknown = server.wait(asks(kMachine, 0)); // nobody knows what that one said

        REQUIRE((ready(unknown, 3000) && told(unknown.get()) == mark));
    }

    // What a report would not bring must not wake either, or the two would go round for ever.
    void whatAReportWouldLeaveOutDoesNotWake()
    {
        WakeServer server;
        const std::string envelope = server.push(WakeServer::command(5, kMachine));
        Json refused = Json::Array{};

        refused.push(base::Crypto::sha256Hex(Json::parse(envelope)->dump()));

        auto result = server.wait(WakeServer::asks(kMachine).set("refused", refused), 1000);

        REQUIRE(!ready(result, 300));
        (void)result.get();
    }

    void wrongRequestsAreRefused()
    {
        WakeServer server;

        const auto post = [&](const std::string& token, const std::string& body)
        {
            return test::Fetch::run("POST", server.url() + "/v1/live", token, body).status;
        };

        UPDRAFT_COMPARE(post("nope", WakeServer::asks(kMachine).dump()), 401);

        // a line is for the machine that signed for it
        UPDRAFT_COMPARE(post("Updraft-Machine junk", WakeServer::asks(kMachine).dump()), 401);
        UPDRAFT_COMPARE(post("", "junk"), 400);
        UPDRAFT_COMPARE(post("", R"({"topics":7})"), 400);
        UPDRAFT_COMPARE(post("", R"({"machine":"../etc"})"), 200); // told that its line is over
        UPDRAFT_COMPARE(test::Fetch::run("GET", server.url() + "/v1/live", "").status, 426);
    }

    void oneMachineHasOnePlace()
    {
        WakeServer server;
        auto first = server.wait(WakeServer::asks(kMachine));
        auto second = server.wait(WakeServer::asks(kMachine));

        REQUIRE(ready(first, 3000));
        REQUIRE(!saysWake(first.get()));
        server.push(WakeServer::command(5, kMachine));
        REQUIRE((ready(second, 3000) && saysWake(second.get())));
    }

    void theServerStopsWithAgentsWaiting()
    {
        auto server = std::make_unique<WakeServer>();
        auto result = server->wait(WakeServer::asks(kMachine));
        const auto began = std::chrono::steady_clock::now();

        server.reset();
        REQUIRE(ready(result, 3000));
        UPDRAFT_COMPARE(result.get().status, 0);
        REQUIRE(std::chrono::steady_clock::now() - began < std::chrono::seconds(3));
    }

    // The whole way: an agent whose next report is hours away takes each command at once.
    void anAgentHearsOfCommandsAtOnce_data()
    {
        test::Rows::column("transport");

        for (const auto t : live::Transports::all())
        {
            test::Rows::newRow(live::Transports::name(t)) << int(t);
        }
    }

    void anAgentHearsOfCommandsAtOnce()
    {
        UPDRAFT_FETCH(int, transport);

        WakeServer server;
        Fixture fixture;

        REQUIRE(fixture.init());

        std::string why;

        fixture.publish("1.0.0", fixture.makePackage("1.0.0", { { "app.txt", "one" } }, &why));
        fixture.setPolicy(1, "1.0.0");

        AgentConfig cfg = fixture.config();
        cfg.checkIntervalMinutes = 240;
        cfg.report.url = server.url() + "/v1/report";

        ::updraft::test::TestMachines::letIn(server.server, cfg.stateDir);
        cfg.report.state = false;
        cfg.report.commands = cfg.report.live = true;
        cfg.report.liveTransports = { live::Transport(transport) };

        const std::string me = agenttest::Fixture::machineHash(cfg);
        TestEngine engine(cfg);

        REQUIRE_MESSAGE(engine.start(&why), why);
        REQUIRE(runUntilIdle(engine));
        test::Wait::wait(500);

        for (int serial = 5; serial < 8; ++serial)
        {
            const auto began = std::chrono::steady_clock::now();

            server.push(WakeServer::command(serial, me), fixture.publisher);
            UPDRAFT_TRY_COMPARE(fixture.lastSerial(engine.db()), std::int64_t(serial), 4000);
            REQUIRE(std::chrono::steady_clock::now() - began < std::chrono::seconds(3));
        }
    }

    // So with what is published: one check for each policy, and none after it.
    void anAgentHearsOfUpdatesAtOnce_data() { anAgentHearsOfCommandsAtOnce_data(); }

    void anAgentHearsOfUpdatesAtOnce()
    {
        UPDRAFT_FETCH(int, transport);

        Fixture fixture;

        REQUIRE(fixture.init());
        fixture.staticRoot = fixture.root + "/www";

        std::string why;

        for (const char* v : { "1.0.0", "2.0.0" })
        {
            fixture.publish(v, fixture.makePackage(v, { { "app.txt", v } }, &why));
        }

        fixture.setPolicy(1, "1.0.0");

        WakeServer server(fixture.staticRoot);
        AgentConfig cfg = fixture.config();
        cfg.checkIntervalMinutes = 240;
        cfg.source.kind = "https";
        cfg.policyRepo = {};
        cfg.products[0].repo = {};
        cfg.source.url = server.url() + "/updates";
        cfg.report.url = server.url() + "/v1/report";

        ::updraft::test::TestMachines::letIn(server.server, cfg.stateDir);
        cfg.report.commands = cfg.report.live = true;
        cfg.report.liveTransports = { live::Transport(transport) };

        TestEngine engine(cfg);
        int checks = 0;

        const auto countChecks = [&](const std::string& name, const Json&)
        {
            checks += name == "checkStarted";
        };

        engine.addEventListener(countChecks);
        REQUIRE_MESSAGE(engine.start(&why), why);
        REQUIRE(runUntilIdle(engine));
        UPDRAFT_COMPARE(fixture.installed(engine.db()), std::string("1.0.0"));
        test::Wait::wait(700);

        const int before = checks;

        fixture.setPolicy(2, "2.0.0");
        server.server.lookForUpdates();
        UPDRAFT_TRY_COMPARE(fixture.installed(engine.db()), std::string("2.0.0"), 8000);
        test::Wait::wait(1500);
        UPDRAFT_COMPARE(checks, before + 1);
    }
};

UPDRAFT_CASE(TstWake, theAddressComesFromTheReports)
UPDRAFT_CASE(TstWake, theOwnerSaysWhichTransports)
UPDRAFT_CASE(TstWake, aWakeMakesOneReport)
UPDRAFT_CASE(TstWake, aFailedReportIsRepeated)
UPDRAFT_CASE(TstWake, wordOfUpdatesAsksForACheck)
UPDRAFT_CASE(TstWake, theServerTellsWhomAnUpdateConcerns)
UPDRAFT_CASE(TstWake, aWakeWithNothingNewBacksOff)
UPDRAFT_CASE(TstWake, theServerHoldsUntilACommandIsForThatMachine)
UPDRAFT_CASE(TstWake, whatAReportWouldLeaveOutDoesNotWake)
UPDRAFT_CASE(TstWake, wrongRequestsAreRefused)
UPDRAFT_CASE(TstWake, oneMachineHasOnePlace)
UPDRAFT_CASE(TstWake, theServerStopsWithAgentsWaiting)
UPDRAFT_DATA_CASE(TstWake, anAgentHearsOfCommandsAtOnce)
UPDRAFT_DATA_CASE(TstWake, anAgentHearsOfUpdatesAtOnce)
