// The agent's boot server with the boot helper: both for real, over their socket, with a stand-in for dnsmasq.
#include "HelperRig.h"
#include "Sockets.h"
#include "updraft/agent/BootServer.h"
#include "updraft/base/Process.h"
#include "updraft/base/Time.h"
#include "updraft/httpserver/HttpServer.h"
#include "updraft/ipc/Server.h"

#include <optional>

using namespace updraft;
using namespace updraft::agent;
using base::Json;
using test::Rig;
using test::Wait;

namespace
{

struct Agent
{
    test::TempDir downloads;
    std::vector<std::string> log, lines;
    std::string code = "none";
    std::optional<boot_net::BootNetwork> named;
    std::unique_ptr<BootServer> server;

    explicit Agent(const std::string& socket, bool withReactor = true)
    {
        test::write(downloads.filePath("vmlinuz"), "kernel");
        test::write(downloads.filePath("initrd.gz"), "initrd");
        NetbootConfig c;
        std::string why;
        REQUIRE_MESSAGE(NetbootConfig::read(*Json::parse(R"({"enabled":true,"dhcp":"helper"})"), "/nowhere", &c, &why),
                        why);
        BootServer::Options o;
        o.scope = base::AppPaths::Scope::User;
        o.downloadsDir = downloads.path();
        o.retry = std::chrono::milliseconds(100);
        o.reactor = withReactor ? &test::TestLoop::loop() : nullptr;
        o.helperSocket = socket;
        BootServer::Host h;
        h.log = [this](const std::string&, const std::string& m)
        {
            log.push_back(m);
        };

        h.chunk = [this](const std::string&, const ScriptChunk& ch)
        {
            lines.push_back(ch.data);
        };

        h.result = [this](const std::string&, const std::string&, const std::string& c_, const std::string&)
        {
            code = c_;
        };

        h.network = [this](const boot_net::BootNetwork& n)
        {
            named = n;
        };

        server = std::make_unique<BootServer>(test::TestLoop::loop(), c, o, h);
    }

    static fleet::Netboot plan(const std::string& host)
    {
        fleet::BootProfile b;
        b.mac = "52:54:00:aa:bb:cc";
        b.hostname = host;
        b.kind = fleet::BootProfile::Kind::Debian;
        b.kernel = { "vmlinuz", base::Crypto::sha256Hex("kernel") };
        b.initrd = { "initrd.gz", base::Crypto::sha256Hex("initrd") };
        b.config = "d-i {{hostname}} {{done_url}}\n";
        fleet::Netboot n;
        n.profiles = { b };
        return n;
    }

    void send(const std::string& host)
    {
        server->setPlan("cmd-" + host, base::Time::now() + std::chrono::hours(1), plan(host));
    }

    bool becomes(const std::string& problem)
    {
        return Wait::waitFor(
            [&]
            {
                return server->problem() == problem;
            },
            10000);
    }

    bool answers() const
    {
        std::string error;
        const auto fd = test::Net::connect("127.0.0.1", server->port(), &error);

        if (fd == test::Net::invalid)
        {
            return false;
        }

        test::Net::close(fd);
        return true;
    }
};

// A rig whose agent can serve HTTP: on a port nobody uses.
struct Machine : Rig
{
    Machine()
    {
        http::HttpServer::Options free;
        free.bindAddress = "127.0.0.1";
        http::HttpServer probe(free, [](const auto&, const auto&) {});
        std::string why;
        REQUIRE_MESSAGE(probe.start(&why), why);
        o.config.network.httpPort = probe.port();
    }
};

} // namespace

class TstBootHelperAgent
{
public:
    void aUsersAgentServesWithTheHelper()
    {
        Machine m;
        m.start();
        Agent a(m.o.places.socket);
        UPDRAFT_COMPARE(a.server->start(), std::string("boot-helper")); // until it has answered
        REQUIRE(a.becomes(""));
        REQUIRE((a.named && a.named->address == "127.0.0.1"));
        UPDRAFT_COMPARE(int(a.server->port()), m.o.config.network.httpPort);
        REQUIRE(m.helper->serving()); // also without a plan: every machine is told to start from its own disk
        UPDRAFT_COMPARE(a.server->refusal(Agent::plan("web01")), std::string());
        a.send("web01");
        REQUIRE(Wait::waitFor(
            [&]
            {
                return m.hosts() == "52:54:00:aa:bb:cc,web01\n";
            },
            5000));
        a.server->setPlan("clear", base::Time::now() + std::chrono::hours(1), {});
        REQUIRE(Wait::waitFor(
            [&]
            {
                return m.hosts().empty();
            },
            5000));
        const auto pid = m.pid();
        a.server.reset();
        REQUIRE(Wait::waitFor(
            [&]
            {
                return !m.helper->serving();
            },
            5000));
        REQUIRE(!base::Process::isAlive(pid));
    }

    void aLeaseShowsInTheCommandsOutput()
    {
        Machine m;
        m.dnsmasq(
            "trap '' HUP\nwhile [ ! -e '" + m.dir.filePath("now") +
            "' ]; do sleep 0.05; done\necho 'dnsmasq-dhcp: DHCPACK(en0) 10.0.0.7 52:54:00:aa:bb:cc web01'\nexec sleep 60");
        m.start();
        Agent a(m.o.places.socket);
        a.server->start();
        REQUIRE(a.becomes(""));
        a.send("web01");
        REQUIRE(Wait::waitFor(
            [&]
            {
                return a.server->plan() && a.server->plan()->verified;
            },
            5000));
        test::write(m.dir.filePath("now"), "");
        REQUIRE(Wait::waitFor(
            [&]
            {
                return base::Text::join(a.lines, "").find("got an address") != std::string::npos;
            },
            5000));
    }

    void aMissingHelperIsWaitedFor()
    {
        Machine m;
        Agent a(m.o.places.socket);
        UPDRAFT_COMPARE(a.server->start(), std::string("boot-helper"));
        UPDRAFT_COMPARE(a.server->refusal(Agent::plan("web01")), std::string("boot-helper"));
        a.server->resume(NetbootPlan::make("cmd-saved", base::Time::now() + std::chrono::hours(1),
                                           Agent::plan("web01"))); // from before the agent stopped
        Wait::wait(400);
        UPDRAFT_COMPARE(a.code, std::string("none"));  // it still waits
        UPDRAFT_COMPARE(a.log.size(), std::size_t(1)); // and says so once
        m.start();
        REQUIRE(a.becomes(""));
        REQUIRE(Wait::waitFor(
            [&]
            {
                return m.hosts() == "52:54:00:aa:bb:cc,web01\n";
            },
            5000));
    }

    void aHelperThatRestartsInterruptsNothing()
    {
        Machine m;
        m.start();
        Agent a(m.o.places.socket);
        a.server->start();
        REQUIRE(a.becomes(""));
        a.send("web01");
        m.helper.reset();
        REQUIRE(a.becomes("boot-helper"));
        REQUIRE((a.server->plan() && a.answers())); // a machine that is installing goes on
        m.start();
        REQUIRE(a.becomes(""));
        REQUIRE(Wait::waitFor(
            [&]
            {
                return m.hosts() == "52:54:00:aa:bb:cc,web01\n";
            },
            5000));
        UPDRAFT_COMPARE(a.code, std::string("none"));
    }

    void theHelpersProblemsAreTheCommands()
    {
        Machine m;
        m.open.insert(m.dir.filePath("dnsmasq"));
        m.start();
        Agent a(m.o.places.socket);
        a.server->start();
        REQUIRE(a.becomes("dnsmasq"));
        m.open.clear();
        REQUIRE(a.becomes(""));
        m.peer = test::kUser + 1; // set up for another account since
        m.helper.reset();
        m.start();
        REQUIRE(Wait::waitFor(
            [&]
            {
                return a.server->problemDetail().find("hung up") != std::string::npos;
            },
            10000));
    }

    void anAddressThatIsNotHereIsAProblem()
    {
        Machine m;
        m.o.config.network.address = m.o.config.network.serveAs = "10.99.99.1";
        m.start();
        Agent a(m.o.places.socket);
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
            ipc::Server other(test::TestLoop::loop(),
                              [&](const std::string&, const Json&)
                              {
                                  return ipc::Reply::ok(*Json::parse(answer));
                              });
            std::string why;
            REQUIRE_MESSAGE(other.listen(dir.filePath("s"), false, &why), why);
            Agent a(dir.filePath("s"));
            a.server->start();
            REQUIRE(Wait::waitFor(
                [&]
                {
                    return a.server->problemDetail().find("the boot helper") == 0 &&
                           a.server->problemDetail().find("not answered") == std::string::npos;
                },
                5000));
            UPDRAFT_COMPARE(a.server->problem(), std::string("boot-helper"));
            UPDRAFT_COMPARE(int(a.server->port()), 0);
        }

        Agent without("/nowhere", false);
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
