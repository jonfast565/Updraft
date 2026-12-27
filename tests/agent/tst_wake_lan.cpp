// Wake-on-LAN: the packet's exact bytes as they arrive on a UDP socket, what an agent reports about itself, and a signed
// wake command from the fleet server to the wire.
#include "RootText.h"
#include "AgentFixture.h"
#include "FleetServer.h"

#include "Fetch.h"
#include "FleetServerTest.h"
#include "TestLoop.h"
#include "Utility.h"
#include "updraft/agent/WakeSender.h"
#include "updraft/base/Crypto.h"
#include "updraft/fleet/CommandBuilder.h"
#include "updraft/fleet/CommandSigner.h"

#include <set>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

using namespace updraft;
using namespace updraft::agent;
using base::Json;

namespace
{

const std::string kMac = "a4:83:e7:01:02:03", kOther = "00:1b:63:aa:bb:cc";

// Listens on a free UDP port of this machine.
class Listener
{
public:
    Listener()
        : m_fd(::socket(AF_INET, SOCK_DGRAM, 0))
    {
        sockaddr_in a{};
        a.sin_family = AF_INET;
        inet_pton(AF_INET, "127.0.0.1", &a.sin_addr);
        REQUIRE(::bind(m_fd, reinterpret_cast<const sockaddr*>(&a), sizeof a) == 0);
        socklen_t n = sizeof a;
        REQUIRE(::getsockname(m_fd, reinterpret_cast<sockaddr*>(&a), &n) == 0);
        m_port = ntohs(a.sin_port);
#ifdef _WIN32
        u_long on = 1;
        ::ioctlsocket(m_fd, FIONBIO, &on);
#else
        ::fcntl(m_fd, F_SETFL, O_NONBLOCK);
#endif
    }

    ~Listener()
    {
#ifdef _WIN32
        ::closesocket(m_fd);
#else
        ::close(m_fd);
#endif
    }

    WakeSender::Destinations here() const
    {
        return [port = m_port]
        {
            return std::vector<WakeSender::Destination>{ { "127.0.0.1", "127.0.0.1", port } };
        };
    }

    const std::vector<std::string>& packets()
    {
        char buf[512];
        for (long n; (n = long(::recv(m_fd, buf, sizeof buf, 0))) > 0;)
        {
            m_packets.emplace_back(buf, std::size_t(n));
        }

        return m_packets;
    }

private:
#ifdef _WIN32
    SOCKET m_fd;
#else
    int m_fd;
#endif
    int m_port = 0;
    std::vector<std::string> m_packets;
};

struct Fleet
{
    FleetServer server
    {
        []
        {
            FleetServer::Options o;
            o.adminToken = "admin";
            return o;
        }()
    };
    Fixture f;
    AgentConfig cfg;
    std::string me;
    std::unique_ptr<TestEngine> engine;

    void init()
    {
        std::string why;
        REQUIRE(FleetServerTest::start(server, &why));
        REQUIRE(f.init());
        f.publish("1.0.0", f.makePackage("1.0.0", { { "app.txt", "one" } }, &why));
        f.setPolicy(1, "1.0.0");
        cfg = f.config();
        cfg.report.url = url() + "/v1/report";
        ::updraft::test::TestMachines::letIn(server, cfg.stateDir);
        cfg.report.commands = true;
        me = agenttest::Fixture::machineHash(cfg);
    }

    void start(const WakeSender::Destinations& to)
    {
        std::string err;
        engine.reset();
        engine = std::make_unique<TestEngine>(cfg);
        engine->setWakeDestinations(to);
        REQUIRE_MESSAGE(engine->start(&err), err);
    }

    std::string url() const { return "http://127.0.0.1:" + std::to_string(server.port()); }

    Json get(const std::string& path) const
    {
        return Json::parse(test::Fetch::run("GET", url() + path, "admin", {}).body).value_or(Json());
    }

    Json mine() const { return get("/admin/wake?machines=" + me)["machines"][0]; }

    void push(const std::string& id, std::int64_t serial) const
    {
        fleet::CommandTarget t;
        t.machines = { me };
        auto built = fleet::CommandBuilder::buildWake({ { kMac, kOther } }, t, base::Time::now(), serial);
        REQUIRE_MESSAGE(built.command, built.error);
        built.command->id = id;
        const auto a = test::Fetch::run("POST", url() + "/admin/commands", "admin", f.sign(*built.command));
        REQUIRE_MESSAGE(a.status == 200, a.body);
    }

    Json result(const std::string& id) const { return get("/admin/commands/" + id + "/machines")["machines"][0]; }

    bool until(const std::function<bool()>& done)
    {
        auto last = std::chrono::steady_clock::now() - std::chrono::seconds(1);
        return test::Wait::waitFor(
            [&]
            {
                if (std::chrono::steady_clock::now() - last > std::chrono::milliseconds(200))
                {
                    engine->checkNow();
                    last = std::chrono::steady_clock::now();
                }

                return done();
            },
            15000);
    }
};

} // namespace

class TstWakeLan
{
public:
    void thePacketArrivesAsTheStandardSays()
    {
        Listener wire;
        test::TestLoop::install();
        io::Scheduler& loop = test::TestLoop::loop();
        WakeSender sender(loop, wire.here());
        UPDRAFT_COMPARE(sender.send({ { kMac, kOther } }), std::string());
        REQUIRE(test::Wait::waitFor(
            [&]
            {
                return wire.packets().size() >= 6;
            },
            5000));
        (void)test::Wait::waitFor(
            []
            {
                return false;
            },
            700);
        UPDRAFT_COMPARE(wire.packets().size(), std::size_t(6)); // three rounds of two, and then quiet
        const std::string& p = wire.packets()[0];
        UPDRAFT_COMPARE(p.size(), std::size_t(102));
        UPDRAFT_COMPARE(p.substr(0, 6), std::string(6, '\xff'));

        for (std::size_t i = 6; i < p.size(); i += 6)
        {
            REQUIRE(p.substr(i, 6) == std::string("\xa4\x83\xe7\x01\x02\x03", 6));
        }

        REQUIRE(wire.packets()[1].substr(96) == std::string("\x00\x1b\x63\xaa\xbb\xcc", 6));
    }

    void itSendsOnlySoMuchAndOnlyWhereItIs()
    {
        Listener wire;
        test::TestLoop::install();
        io::Scheduler& loop = test::TestLoop::loop();
        fleet::Wake many;

        for (int i = 0; i < int(fleet::Wake::kMaxAddresses); ++i)
        {
            many.macs.push_back(std::string("02:00:00:00:01:") + "0123456789abcdef"[i / 16] +
                                "0123456789abcdef"[i % 16]);
        }

        WakeSender sender(loop, wire.here());
        UPDRAFT_COMPARE(sender.send(many), std::string());
        UPDRAFT_COMPARE(sender.send(many), std::string());
        UPDRAFT_COMPARE(sender.send({ { kMac } }), std::string("busy"));
        WakeSender alone(loop,
                         []
                         {
                             return std::vector<WakeSender::Destination>{};
                         });
        UPDRAFT_COMPARE(alone.send({ { kMac } }), std::string("network"));
        std::set<std::string> macs;

        for (const NetworkCard& c : NetworkCard::all())
        {
            REQUIRE_MESSAGE(fleet::Wake::validMac(c.mac), c.name); // a real one, never the system's placeholder
            REQUIRE_MESSAGE(macs.insert(c.mac).second, c.name);
        }

#ifdef __APPLE__
        REQUIRE(!macs.empty()); // every Mac has one
#endif

        for (const auto& d : WakeSender::broadcasts())
        {
            UPDRAFT_COMPARE(d.port, 9);
            REQUIRE(!d.from.empty());
        }
    }

    void theOwnerTurnsItOn()
    {
        const auto read = [](const std::string& more, std::string* why)
        {
            return AgentConfig::fromJson(
                R"({"root_certificate":")" UPDRAFT_TEST_ROOT
                R"(","policy_repo":"a/p","products":[],"report":{"url":"https://x.example/v1/report","commands":true)" +
                    more + "}",
                why);
        };

        std::string why;
        const auto c = read(R"(,"wake":{"network":"office-2"}},"wake":{"send":true})", &why);
        REQUIRE_MESSAGE(c, why);
        UPDRAFT_COMPARE(c->report.wakeNetwork, std::string("office-2"));
        REQUIRE(c->wakeSend);
        const auto off = read("}", &why);
        REQUIRE_MESSAGE(off, why);
        REQUIRE((!off->wakeSend && off->report.wakeNetwork.empty()));

        for (const char* bad :
             {
                 R"(,"wake":{}})", R"(,"wake":true})", R"(,"wake":{"network":""}})",
                 R"(,"wake":{"network":"two words"}})", R"(},"wake":{"send":true})",
                 R"(,"wake":{"network":"a"}},"wake":{"send":"yes"})", R"(,"wake":{"network":"a"}},"wake":{})",
                 R"(,"wake":{"network":"a b"}},"wake":{"send":true})"
             })
        {
            why.clear();
            REQUIRE_MESSAGE(!read(bad, &why), bad);
            REQUIRE_MESSAGE(why.find("wake") != std::string::npos, bad << " " << why);
        }

        REQUIRE(!AgentConfig::fromJson(
            R"({"root_certificate":")" UPDRAFT_TEST_ROOT
            R"(","policy_repo":"a/p","products":[],"report":{"url":"https://x.example/v1/report","wake":{"network":"a"}},"wake":{"send":true}})",
            &why));
        REQUIRE_MESSAGE(why.find("report.commands") != std::string::npos,
                        why); // without commands it could never be asked
    }

    void nothingIsReportedOrSentUntilTheOwnerAgrees()
    {
        Fleet w;
        w.init();
        Listener wire;
        w.start(wire.here());
        w.push("wake-1", 1);
        REQUIRE(w.until(
            [&]
            {
                return !w.result("wake-1")["outcome"].asString().empty();
            }));
        UPDRAFT_COMPARE(w.result("wake-1")["outcome"].asString(), std::string("refused"));
        UPDRAFT_COMPARE(w.result("wake-1")["code"].asString(), std::string("wake-off"));
        REQUIRE(wire.packets().empty());
        REQUIRE(!w.mine().contains("network"));
    }

    void anApprovedCommandReachesTheWire()
    {
        Fleet w;
        w.init();
        w.cfg.report.wakeNetwork = "office-2";
        w.cfg.wakeSend = true;
        Listener wire;
        w.start(wire.here());
        const bool reported = w.until(
            [&]
            {
                return w.mine()["network"].asString() == "office-2";
            });
        REQUIRE_MESSAGE(reported, w.mine().dump());
        UPDRAFT_COMPARE(w.mine()["macs"].size(), NetworkCard::all().size());
        UPDRAFT_COMPARE(w.mine()["sender"]["id"].asString(), w.me);

        w.push("wake-1", 1);
        REQUIRE(w.until(
            [&]
            {
                return !w.result("wake-1")["outcome"].asString().empty();
            }));
        UPDRAFT_COMPARE(w.result("wake-1")["outcome"].asString(), std::string("applied"));
        UPDRAFT_COMPARE(w.result("wake-1")["code"].asString(), std::string("sent"));
        REQUIRE(test::Wait::waitFor(
            [&]
            {
                return wire.packets().size() >= 6;
            },
            5000));

        // the owner changes their mind: the server forgets the addresses
        w.cfg.report.wakeNetwork.clear();
        w.cfg.wakeSend = false;
        w.start(wire.here());
        REQUIRE(w.until(
            [&]
            {
                return !w.mine().contains("network");
            }));
    }
};

UPDRAFT_CASE(TstWakeLan, thePacketArrivesAsTheStandardSays)
UPDRAFT_CASE(TstWakeLan, itSendsOnlySoMuchAndOnlyWhereItIs)
UPDRAFT_CASE(TstWakeLan, theOwnerTurnsItOn)
UPDRAFT_CASE(TstWakeLan, nothingIsReportedOrSentUntilTheOwnerAgrees)
UPDRAFT_CASE(TstWakeLan, anApprovedCommandReachesTheWire)
