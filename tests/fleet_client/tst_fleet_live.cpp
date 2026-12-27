// The console's client on the live channel of a real fleet server: a list is asked for again when it changed and not
// otherwise, by whichever transport, and an open console keeps nobody signed in.
#include "../accounts/AccountsServer.h"
#include "../support/TestLoop.h"
#include "updraft/fleet/CommandSigner.h"
#include "updraft/fleet_client/FleetClient.h"
#include "updraft/io_curl/CurlHttpClient.h"

using namespace updraft;
using namespace std::chrono_literals;
using base::Json;
using fleet_client::FleetClient;
using test::AccountsServer;

class TstFleetLive
{
    struct Console
    {
        io::CurlHttpClient http{ test::TestLoop::loop() };
        FleetClient client{ test::TestLoop::loop(), http };
        int machines = 0, compliance = 0, fleet = 0, commands = 0, lives = 0;
        std::string ended;

        Console()
        {
            FleetClient::Listener l;
            l.machinesChanged = [this]
            {
                ++machines;
            };

            l.complianceChanged = [this]
            {
                ++compliance;
            };

            l.fleetChanged = [this]
            {
                ++fleet;
            };

            l.commandsChanged = [this]
            {
                ++commands;
            };

            l.liveChanged = [this](bool on)
            {
                lives += on;
            };

            l.sessionEnded = [this](const std::string& why)
            {
                ended = why;
            };

            client.setListener(std::move(l));
        }

        void start(AccountsServer& s, const std::string& token)
        {
            fleet_client::Session session;
            session.token = token;
            session.shared = token == "shared";
            UPDRAFT_COMPARE(client.setSession(s.base(), session), std::string());
            client.startPolling(1h); // so that only the line brings anything
            UPDRAFT_TRY((client.live() && machines && compliance && fleet && commands), 5000);
            UPDRAFT_TRY(client.settled(),
                        20000); // with what the first word on the line brought; a slow server is asked later
            machines = compliance = fleet = commands = 0;
        }
    };

    static Json state()
    {
        const Json product =
            Json().set("product", "app").set("installed", "1.0.0").set("channel", "stable").set("install_mode", "auto");
        const Json entry = Json()
                               .set("type", "state")
                               .set("machine", AccountsServer::kMachine)
                               .set("platform", "macos")
                               .set("agent", "1.0")
                               .set("products", Json(Json::Array{}).push(product));
        return Json().set("machine", AccountsServer::kMachine).set("reports", Json(Json::Array{}).push(entry));
    }

    static std::string command(std::int64_t serial)
    {
        fleet::Command c;
        c.id = "cmd-" + std::to_string(serial);
        c.account = "alex";
        c.serial = serial;
        c.issued = base::Time::now() - 30s;
        c.expires = c.issued + 1h;
        c.action = fleet::CommandAction::CheckNow;
        c.machines = { AccountsServer::kMachine };
        static const auto keys = base::Crypto::generateKeyPair();
        return fleet::CommandSigner::sign(c, std::string_view(keys.secretKey));
    }

public:
    void onlyWhatChangedIsAskedForAgain_data()
    {
        test::Rows::column("transport");

        for (const auto t : live::Transports::all())
        {
            test::Rows::newRow(live::Transports::name(t)) << int(t);
        }
    }

    void onlyWhatChangedIsAskedForAgain()
    {
        UPDRAFT_FETCH(int, transport);
        AccountsServer s;
        s.options().live.offers = { live::Transport(transport) };
        s.start();
        Console c;
        c.start(s, "shared");
        REQUIRE(c.client.transport() == live::Transport(transport));
        int hints = 0;
        const auto watch = c.client.watch({ "command:cmd-5", "record" },
                                          [&]
                                          {
                                              ++hints;
                                          });
        test::Wait::wait(400);
        hints = 0;
        UPDRAFT_COMPARE(s.call("POST", "/admin/commands", "shared", *Json::parse(command(5))).status, 200);
        UPDRAFT_TRY_COMPARE(c.commands, 1, 17000); // a slow server is asked at most 15 s apart
        UPDRAFT_TRY(hints >= 1, 2000);
        test::Wait::wait(300);
        UPDRAFT_COMPARE(c.machines + c.compliance + c.fleet, 0);
        c.client.unwatch(watch);
        UPDRAFT_COMPARE(s.call("POST", "/v1/report", "", state()).status, 200);
        UPDRAFT_TRY((c.machines >= 1 && c.compliance >= 1 && c.fleet >= 1), 17000);
        UPDRAFT_COMPARE(c.client.machines().size(), std::size_t(1));
    }

    // Hundreds of reports in a second are a few questions, and the last answer has them all.
    void aBusyFleetIsNotAskedForEachChange()
    {
        AccountsServer s;
        s.start();
        Console c;
        c.start(s, "shared");
        const auto until = std::chrono::steady_clock::now() + 1500ms;
        int reports = 0;

        while (std::chrono::steady_clock::now() < until)
        {
            (void)s.call("POST", "/v1/report", "", state());
            ++reports;
        }

        test::Wait::wait(1200);
        REQUIRE_MESSAGE((reports > 30 && c.machines >= 1 && c.machines <= 8), c.machines);
    }

    void anOpenConsoleKeepsNobodySignedIn()
    {
        AccountsServer s;
        s.start();
        s.add("vera", accounts::Role::Viewer);
        Console c;
        c.start(s, s.token("vera"));
        s.clock += 13 * 3600; // past the idle limit; the line was open all the time
        UPDRAFT_COMPARE(s.call("POST", "/v1/report", "", state()).status, 200);
        UPDRAFT_TRY(!c.ended.empty(), 8000);
        REQUIRE(!c.client.live());
        test::Wait::wait(500);
        UPDRAFT_COMPARE(c.machines, 0);
    }

    // Signing out elsewhere or a disabled account ends the line too, not only the next request.
    void aDisabledAccountHearsNothingMore()
    {
        AccountsServer s;
        s.start();
        const std::string id = s.add("vera", accounts::Role::Viewer);
        s.add("root", accounts::Role::Admin);
        Console c;
        c.start(s, s.token("vera"));
        UPDRAFT_COMPARE(s.call("PUT", "/admin/accounts/" + id, s.token("root"), Json().set("enabled", false)).status,
                        200);
        UPDRAFT_TRY(!c.ended.empty(), 8000);
        REQUIRE(!c.client.live());
    }
};

UPDRAFT_DATA_CASE(TstFleetLive, onlyWhatChangedIsAskedForAgain)
UPDRAFT_CASE(TstFleetLive, aBusyFleetIsNotAskedForEachChange)
UPDRAFT_CASE(TstFleetLive, anOpenConsoleKeepsNobodySignedIn)
UPDRAFT_CASE(TstFleetLive, aDisabledAccountHearsNothingMore)
