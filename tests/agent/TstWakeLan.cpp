// Wake-on-LAN: the packet's exact bytes as they arrive on a UDP socket, what an agent reports about itself, and a
// signed wake command from the fleet server to the wire.
#include "Fleet.h"
#include "Listener.h"
#include "support/Bytes.h"
#include "support/DeadlineTimer.h"
#include "support/ElapsedTimer.h"
#include "support/Env.h"
#include "support/Log.h"
#include "support/Random.h"
#include "support/Regex.h"
#include "support/RegexMatch.h"
#include "support/RegexMatchIterator.h"
#include "support/RootText.h"
#include "support/Sys.h"
#include "support/TestLoop.h"
#include "support/Uuid.h"
#include "updraft/agent/WakeSender.h"
#include "updraft/agent_config/AgentConfig.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Sha256.h"
#include "updraft/fleet/CommandContext.h"
#include "updraft/fleet/CommandSigner.h"
#include "updraft/fleet/CommandVerifier.h"
#include "updraft/fleet/SentCommand.h"
#include "updraft/fleet/SerialsJson.h"
#include "updraft/fleet/VerifiedCommand.h"
#include "updraft/machine_facts/NetworkCard.h"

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

class TstWakeLan
{
public:
    void thePacketArrivesAsTheStandardSays()
    {
        Listener wire;

        test::TestLoop::install();

        io::Scheduler& loop = test::TestLoop::loop();
        WakeSender sender(loop, wire.here());

        UPDRAFT_COMPARE(sender.send({ { Fleet::kMac, Fleet::kOther } }), std::string());

        const auto done = [&]
        {
            return wire.packets().size() >= 6;
        };

        REQUIRE(test::Wait::waitFor(done, 5000));

        const auto never = []
        {
            return false;
        };

        (void)test::Wait::waitFor(never, 700);
        UPDRAFT_COMPARE(wire.packets().size(), std::size_t(6)); // three rounds of two, and then quiet

        const std::string& packet = wire.packets()[0];

        UPDRAFT_COMPARE(packet.size(), std::size_t(102));
        UPDRAFT_COMPARE(packet.substr(0, 6), std::string(6, '\xff'));

        for (std::size_t i = 6; i < packet.size(); i += 6)
        {
            REQUIRE(packet.substr(i, 6) == std::string("\xa4\x83\xe7\x01\x02\x03", 6));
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
        UPDRAFT_COMPARE(sender.send({ { Fleet::kMac } }), std::string("busy"));

        const auto destinations = []
        {
            return std::vector<WakeSender::Destination>{};
        };

        WakeSender alone(loop, destinations);

        UPDRAFT_COMPARE(alone.send({ { Fleet::kMac } }), std::string("network"));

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
        const auto content = read(R"(,"wake":{"network":"office-2"}},"wake":{"send":true})", &why);

        REQUIRE_MESSAGE(content, why);
        UPDRAFT_COMPARE(content->report.wakeNetwork, std::string("office-2"));
        REQUIRE(content->wakeSend);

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
        Fleet fleet;

        fleet.init();

        Listener wire;

        fleet.start(wire.here());
        fleet.push("wake-1", 1);

        const auto done = [&]
        {
            return !fleet.result("wake-1")["outcome"].asString().empty();
        };

        REQUIRE(fleet.until(done));
        UPDRAFT_COMPARE(fleet.result("wake-1")["outcome"].asString(), std::string("refused"));
        UPDRAFT_COMPARE(fleet.result("wake-1")["code"].asString(), std::string("wake-off"));
        REQUIRE(wire.packets().empty());
        REQUIRE(!fleet.mine().contains("network"));
    }

    void anApprovedCommandReachesTheWire()
    {
        Fleet fleet;

        fleet.init();
        fleet.cfg.report.wakeNetwork = "office-2";
        fleet.cfg.wakeSend = true;

        Listener wire;

        fleet.start(wire.here());

        const auto done = [&]
        {
            return fleet.mine()["network"].asString() == "office-2";
        };

        const bool reported = fleet.until(done);

        REQUIRE_MESSAGE(reported, fleet.mine().dump());
        UPDRAFT_COMPARE(fleet.mine()["macs"].size(), NetworkCard::all().size());
        UPDRAFT_COMPARE(fleet.mine()["sender"]["id"].asString(), fleet.me);

        fleet.push("wake-1", 1);

        const auto hasResult = [&]
        {
            return !fleet.result("wake-1")["outcome"].asString().empty();
        };

        REQUIRE(fleet.until(hasResult));
        UPDRAFT_COMPARE(fleet.result("wake-1")["outcome"].asString(), std::string("applied"));
        UPDRAFT_COMPARE(fleet.result("wake-1")["code"].asString(), std::string("sent"));

        const auto hasSentAll = [&]
        {
            return wire.packets().size() >= 6;
        };

        REQUIRE(test::Wait::waitFor(hasSentAll, 5000));

        // the owner changes their mind: the server forgets the addresses
        fleet.cfg.report.wakeNetwork.clear();
        fleet.cfg.wakeSend = false;
        fleet.start(wire.here());

        const auto hasNoNetwork = [&]
        {
            return !fleet.mine().contains("network");
        };

        REQUIRE(fleet.until(hasNoNetwork));
    }
};

UPDRAFT_CASE(TstWakeLan, thePacketArrivesAsTheStandardSays)
UPDRAFT_CASE(TstWakeLan, itSendsOnlySoMuchAndOnlyWhereItIs)
UPDRAFT_CASE(TstWakeLan, theOwnerTurnsItOn)
UPDRAFT_CASE(TstWakeLan, nothingIsReportedOrSentUntilTheOwnerAgrees)
UPDRAFT_CASE(TstWakeLan, anApprovedCommandReachesTheWire)
