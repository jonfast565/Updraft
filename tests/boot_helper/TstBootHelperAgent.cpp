// The agent's boot server with the boot helper: both for real, over their socket, with a stand-in for dnsmasq.
#include "BootHelperAgent.h"
#include "Machine.h"
#include "Rig.h"
#include "support/Test.h"
#include "updraft/base/Process.h"
#include "updraft/base/Time.h"
#include "updraft/ipc/Server.h"

using namespace updraft;
using namespace updraft::agent;
using base::Json;
using test::Wait;

class TstBootHelperAgent
{
public:
    void aUsersAgentServesWithTheHelper()
    {
        Machine machine;

        machine.start();

        BootHelperAgent agent(machine.o.places.socket);

        UPDRAFT_COMPARE(agent.server->start(), std::string("boot-helper")); // until it has answered
        REQUIRE(agent.becomes(""));
        REQUIRE((agent.named && agent.named->address == "127.0.0.1"));
        UPDRAFT_COMPARE(int(agent.server->port()), machine.o.config.network.httpPort);
        REQUIRE(machine.helper->serving()); // also without a plan: every machine is told to start from its own disk
        UPDRAFT_COMPARE(agent.server->refusal(BootHelperAgent::plan("web01")), std::string());
        agent.send("web01");

        const auto done = [&]
        {
            return machine.hosts() == "52:54:00:aa:bb:cc,web01\n";
        };

        REQUIRE(Wait::waitFor(done, 5000));
        agent.server->setPlan("clear", base::Time::now() + std::chrono::hours(1), {});

        const auto hasNoHosts = [&]
        {
            return machine.hosts().empty();
        };

        REQUIRE(Wait::waitFor(hasNoHosts, 5000));

        const auto pid = machine.pid();

        agent.server.reset();

        const auto hasStopped = [&]
        {
            return !machine.helper->serving();
        };

        REQUIRE(Wait::waitFor(hasStopped, 5000));
        REQUIRE(!base::Process::isAlive(pid));
    }

    void aLeaseShowsInTheCommandsOutput()
    {
        Machine machine;

        machine.dnsmasq(
            "trap '' HUP\nwhile [ ! -e '" + machine.dir.filePath("now") +
            "' ]; do sleep 0.05; done\necho 'dnsmasq-dhcp: DHCPACK(en0) 10.0.0.7 52:54:00:aa:bb:cc web01'\nexec sleep 60");
        machine.start();

        BootHelperAgent agent(machine.o.places.socket);

        agent.server->start();
        REQUIRE(agent.becomes(""));
        agent.send("web01");

        const auto done = [&]
        {
            return agent.server->plan() && agent.server->plan()->verified;
        };

        REQUIRE(Wait::waitFor(done, 5000));
        test::write(machine.dir.filePath("now"), "");

        const auto hasAddress = [&]
        {
            return base::Text::join(agent.lines, "").find("got an address") != std::string::npos;
        };

        REQUIRE(Wait::waitFor(hasAddress, 5000));
    }

    void aMissingHelperIsWaitedFor()
    {
        Machine machine;
        BootHelperAgent agent(machine.o.places.socket);

        UPDRAFT_COMPARE(agent.server->start(), std::string("boot-helper"));
        UPDRAFT_COMPARE(agent.server->refusal(BootHelperAgent::plan("web01")), std::string("boot-helper"));
        agent.server->resume(NetbootPlan::make("cmd-saved", base::Time::now() + std::chrono::hours(1),
                                               BootHelperAgent::plan("web01"))); // from before the agent stopped
        Wait::wait(400);
        UPDRAFT_COMPARE(agent.code, std::string("none"));  // it still waits
        UPDRAFT_COMPARE(agent.log.size(), std::size_t(1)); // and says so once
        machine.start();
        REQUIRE(agent.becomes(""));

        const auto done = [&]
        {
            return machine.hosts() == "52:54:00:aa:bb:cc,web01\n";
        };

        REQUIRE(Wait::waitFor(done, 5000));
    }

    void aHelperThatRestartsInterruptsNothing()
    {
        Machine machine;

        machine.start();

        BootHelperAgent agent(machine.o.places.socket);

        agent.server->start();
        REQUIRE(agent.becomes(""));
        agent.send("web01");
        machine.helper.reset();
        REQUIRE(agent.becomes("boot-helper"));
        REQUIRE((agent.server->plan() && agent.answers())); // a machine that is installing goes on
        machine.start();
        REQUIRE(agent.becomes(""));

        const auto done = [&]
        {
            return machine.hosts() == "52:54:00:aa:bb:cc,web01\n";
        };

        REQUIRE(Wait::waitFor(done, 5000));
        UPDRAFT_COMPARE(agent.code, std::string("none"));
    }

    void theHelpersProblemsAreTheCommands()
    {
        Machine machine;

        machine.open.insert(machine.dir.filePath("dnsmasq"));
        machine.start();

        BootHelperAgent agent(machine.o.places.socket);

        agent.server->start();
        REQUIRE(agent.becomes("dnsmasq"));
        machine.open.clear();
        REQUIRE(agent.becomes(""));
        machine.peer = test::kUser + 1; // set up for another account since
        machine.helper.reset();
        machine.start();

        const auto done = [&]
        {
            return agent.server->problemDetail().find("hung up") != std::string::npos;
        };

        REQUIRE(Wait::waitFor(done, 10000));
    }

    void anAddressThatIsNotHereIsAProblem()
    {
        Machine machine;
        machine.o.config.network.address = machine.o.config.network.serveAs = "10.99.99.1";

        machine.start();

        BootHelperAgent agent(machine.o.places.socket);

        agent.server->start();
        REQUIRE(agent.becomes("interface"));
        REQUIRE(!machine.helper->serving());
    }

    void anotherVersionOrNonsenseIsRefused()
    {
        for (const char* answer :
             { R"({"protocol":2,"network":{}})", R"({"protocol":1,"network":{"interface":"en0"}})", R"({})" })
        {
            test::TempDir dir;

            const auto handler = [&](const std::string&, const Json&)
            {
                return ipc::Reply::ok(*Json::parse(answer));
            };

            ipc::Server other(test::TestLoop::loop(), handler);
            std::string why;

            REQUIRE_MESSAGE(other.listen(dir.filePath("s"), false, &why), why);

            BootHelperAgent agent(dir.filePath("s"));

            agent.server->start();

            const auto done = [&]
            {
                return agent.server->problemDetail().find("the boot helper") == 0 &&
                       agent.server->problemDetail().find("not answered") == std::string::npos;
            };

            REQUIRE(Wait::waitFor(done, 5000));
            UPDRAFT_COMPARE(agent.server->problem(), std::string("boot-helper"));
            UPDRAFT_COMPARE(int(agent.server->port()), 0);
        }

        BootHelperAgent without("/nowhere", false);

        UPDRAFT_COMPARE(without.server->start(), std::string("boot-helper"));
    }

    void theNetworkIsTheHelpersToKnow()
    {
        NetbootConfig config;
        std::string why;

        for (const char* key : { "interface", "address", "ipxe", "dhcp_range", "http_port", "dnsmasq" })
        {
            Json parsed = *Json::parse(R"({"enabled":true,"dhcp":"helper"})");

            parsed.set(key, "x");
            REQUIRE(!NetbootConfig::read(parsed, "/s", &config, &why));
            REQUIRE_MESSAGE(why.find(std::string("netboot.") + key) == 0, why);
        }

        REQUIRE(!NetbootConfig::read(*Json::parse(R"({"enabled":true,"dhcp":"other"})"), "/s", &config, &why));
        REQUIRE(why.find("helper") != std::string::npos);
        REQUIRE(NetbootConfig::read(*Json::parse(R"({"enabled":true,"dhcp":"helper","report_clients":true})"), "/s",
                                    &config, &why));
        REQUIRE((config.helper && config.reportClients && !config.runsDnsmasq()));
    }
};

UPDRAFT_CASE(TstBootHelperAgent, aUsersAgentServesWithTheHelper)
UPDRAFT_CASE(TstBootHelperAgent, aLeaseShowsInTheCommandsOutput)
UPDRAFT_CASE(TstBootHelperAgent, aMissingHelperIsWaitedFor)
UPDRAFT_CASE(TstBootHelperAgent, aHelperThatRestartsInterruptsNothing)
UPDRAFT_CASE(TstBootHelperAgent, theHelpersProblemsAreTheCommands)
UPDRAFT_CASE(TstBootHelperAgent, anAddressThatIsNotHereIsAProblem)
UPDRAFT_CASE(TstBootHelperAgent, anotherVersionOrNonsenseIsRefused)
UPDRAFT_CASE(TstBootHelperAgent, theNetworkIsTheHelpersToKnow)
