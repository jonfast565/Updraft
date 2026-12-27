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
        Machine m;
        m.start();
        BootHelperAgent a(m.o.places.socket);
        UPDRAFT_COMPARE(a.server->start(), std::string("boot-helper")); // until it has answered
        REQUIRE(a.becomes(""));
        REQUIRE((a.named && a.named->address == "127.0.0.1"));
        UPDRAFT_COMPARE(int(a.server->port()), m.o.config.network.httpPort);
        REQUIRE(m.helper->serving()); // also without a plan: every machine is told to start from its own disk
        UPDRAFT_COMPARE(a.server->refusal(BootHelperAgent::plan("web01")), std::string());
        a.send("web01");
        const auto done = [&]
        {
            return m.hosts() == "52:54:00:aa:bb:cc,web01\n";
        };

        REQUIRE(Wait::waitFor(done, 5000));
        a.server->setPlan("clear", base::Time::now() + std::chrono::hours(1), {});
        const auto hasNoHosts = [&]
        {
            return m.hosts().empty();
        };

        REQUIRE(Wait::waitFor(hasNoHosts, 5000));
        const auto pid = m.pid();
        a.server.reset();
        const auto hasStopped = [&]
        {
            return !m.helper->serving();
        };

        REQUIRE(Wait::waitFor(hasStopped, 5000));
        REQUIRE(!base::Process::isAlive(pid));
    }

    void aLeaseShowsInTheCommandsOutput()
    {
        Machine m;
        m.dnsmasq(
            "trap '' HUP\nwhile [ ! -e '" + m.dir.filePath("now") +
            "' ]; do sleep 0.05; done\necho 'dnsmasq-dhcp: DHCPACK(en0) 10.0.0.7 52:54:00:aa:bb:cc web01'\nexec sleep 60");
        m.start();
        BootHelperAgent a(m.o.places.socket);
        a.server->start();
        REQUIRE(a.becomes(""));
        a.send("web01");
        const auto done = [&]
        {
            return a.server->plan() && a.server->plan()->verified;
        };

        REQUIRE(Wait::waitFor(done, 5000));
        test::write(m.dir.filePath("now"), "");
        const auto hasAddress = [&]
        {
            return base::Text::join(a.lines, "").find("got an address") != std::string::npos;
        };

        REQUIRE(Wait::waitFor(hasAddress, 5000));
    }

    void aMissingHelperIsWaitedFor()
    {
        Machine m;
        BootHelperAgent a(m.o.places.socket);
        UPDRAFT_COMPARE(a.server->start(), std::string("boot-helper"));
        UPDRAFT_COMPARE(a.server->refusal(BootHelperAgent::plan("web01")), std::string("boot-helper"));
        a.server->resume(NetbootPlan::make("cmd-saved", base::Time::now() + std::chrono::hours(1),
                                           BootHelperAgent::plan("web01"))); // from before the agent stopped
        Wait::wait(400);
        UPDRAFT_COMPARE(a.code, std::string("none"));  // it still waits
        UPDRAFT_COMPARE(a.log.size(), std::size_t(1)); // and says so once
        m.start();
        REQUIRE(a.becomes(""));
        const auto done = [&]
        {
            return m.hosts() == "52:54:00:aa:bb:cc,web01\n";
        };

        REQUIRE(Wait::waitFor(done, 5000));
    }

    void aHelperThatRestartsInterruptsNothing()
    {
        Machine m;
        m.start();
        BootHelperAgent a(m.o.places.socket);
        a.server->start();
        REQUIRE(a.becomes(""));
        a.send("web01");
        m.helper.reset();
        REQUIRE(a.becomes("boot-helper"));
        REQUIRE((a.server->plan() && a.answers())); // a machine that is installing goes on
        m.start();
        REQUIRE(a.becomes(""));
        const auto done = [&]
        {
            return m.hosts() == "52:54:00:aa:bb:cc,web01\n";
        };

        REQUIRE(Wait::waitFor(done, 5000));
        UPDRAFT_COMPARE(a.code, std::string("none"));
    }

    void theHelpersProblemsAreTheCommands()
    {
        Machine m;
        m.open.insert(m.dir.filePath("dnsmasq"));
        m.start();
        BootHelperAgent a(m.o.places.socket);
        a.server->start();
        REQUIRE(a.becomes("dnsmasq"));
        m.open.clear();
        REQUIRE(a.becomes(""));
        m.peer = test::kUser + 1; // set up for another account since
        m.helper.reset();
        m.start();
        const auto done = [&]
        {
            return a.server->problemDetail().find("hung up") != std::string::npos;
        };

        REQUIRE(Wait::waitFor(done, 10000));
    }

    void anAddressThatIsNotHereIsAProblem()
    {
        Machine m;
        m.o.config.network.address = m.o.config.network.serveAs = "10.99.99.1";
        m.start();
        BootHelperAgent a(m.o.places.socket);
        a.server->start();
        REQUIRE(a.becomes("interface"));
        REQUIRE(!m.helper->serving());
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
            BootHelperAgent a(dir.filePath("s"));
            a.server->start();
            const auto done = [&]
            {
                return a.server->problemDetail().find("the boot helper") == 0 &&
                       a.server->problemDetail().find("not answered") == std::string::npos;
            };

            REQUIRE(Wait::waitFor(done, 5000));
            UPDRAFT_COMPARE(a.server->problem(), std::string("boot-helper"));
            UPDRAFT_COMPARE(int(a.server->port()), 0);
        }

        BootHelperAgent without("/nowhere", false);
        UPDRAFT_COMPARE(without.server->start(), std::string("boot-helper"));
    }

    void theNetworkIsTheHelpersToKnow()
    {
        NetbootConfig c;
        std::string why;

        for (const char* key : { "interface", "address", "ipxe", "dhcp_range", "http_port", "dnsmasq" })
        {
            Json o = *Json::parse(R"({"enabled":true,"dhcp":"helper"})");
            o.set(key, "x");
            REQUIRE(!NetbootConfig::read(o, "/s", &c, &why));
            REQUIRE_MESSAGE(why.find(std::string("netboot.") + key) == 0, why);
        }

        REQUIRE(!NetbootConfig::read(*Json::parse(R"({"enabled":true,"dhcp":"other"})"), "/s", &c, &why));
        REQUIRE(why.find("helper") != std::string::npos);
        REQUIRE(NetbootConfig::read(*Json::parse(R"({"enabled":true,"dhcp":"helper","report_clients":true})"), "/s", &c,
                                    &why));
        REQUIRE((c.helper && c.reportClients && !c.runsDnsmasq()));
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
