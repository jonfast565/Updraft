// libs/fleet_client against a stand-in admin API (TestHttpServer) on curl: the address rules, polling the four lists,
// the problem text for a refused token, a server error and a server that is gone, and request().
#include "updraft/fleet_client/FleetClient.h"
#include "updraft/io_curl/CurlHttpClient.h"

#include "Test.h"
#include "../support/TestHttpServer.h"
#include "../support/TestLoop.h"

#include <atomic>
#include <string>

using namespace updraft;
using base::Json;
using fleet_client::FleetClient;

class TstFleetClient
{
public:
    // The admin API: answers as `status` says, and records the last request's method, target, body and token.
    struct Api
    {
        std::atomic<int> status{ 200 };
        test::TestHttpServer::Request last;
        test::TestHttpServer server
        {
            [this](const std::shared_ptr<test::TestHttpServer::Connection>& c, const test::TestHttpServer::Request& r)
            {
                last = r;
                const int s = status;
                std::string body = s != 200                          ? R"({"error":"no"})"
                                   : r.target == "/admin/machines"   ? R"({"machines":[{"id":"m1"},{"id":"m2"}]})"
                                   : r.target == "/admin/commands"   ? R"({"commands":[{"serial":3}]})"
                                   : r.target == "/admin/compliance" ? R"({"passing":1})"
                                   : r.target == "/admin/fleet"      ? R"({"products":{}})"
                                   : r.method == "POST"              ? R"({"saved":true})"
                                                                     : "not json";
                c->write(test::TestHttpServer::statusLine(s) + "Content-Type: application/json\r\nContent-Length: " +
                         std::to_string(body.size()) + "\r\nConnection: close\r\n\r\n" + body);
                c->close();
            }
        };
    };

    void addressRules()
    {
        io::CurlHttpClient http(test::TestLoop::loop());
        FleetClient c(test::TestLoop::loop(), http);
        const std::string https = "The server address must be an https URL.";
        UPDRAFT_COMPARE(c.setServer("http://fleet.example.com", "t"), https);
        UPDRAFT_COMPARE(c.setServer("ftp://fleet.example.com", "t"), https);
        UPDRAFT_COMPARE(c.setServer("not a url", "t"), https);
        UPDRAFT_COMPARE(c.setServer("https://me:pw@fleet.example.com", "t"),
                        std::string("The server address must not contain a user name or password."));
        UPDRAFT_COMPARE(c.setServer("https://fleet.example.com", "a\nb"),
                        std::string("The admin token must be a single line."));
        REQUIRE(!c.configured());
        UPDRAFT_COMPARE(c.setServer("http://127.0.0.1:8080", "t"), std::string());
        UPDRAFT_COMPARE(c.setServer("http://localhost:8080", "t"), std::string());
        UPDRAFT_COMPARE(c.setServer("https://fleet.example.com", "t"), std::string());
        REQUIRE(c.configured());
        int status = -1; // unconfigured requests answer at once, with no status
        FleetClient fresh(test::TestLoop::loop(), http);
        fresh.request("GET", "/admin/machines", {},
                      [&](int s, const Json&)
                      {
                          status = s;
                      });
        UPDRAFT_COMPARE(status, 0);
    }

    // An answer without end is given up, and whoever asked hears of it.
    void anAnswerHasALimit()
    {
        test::TestHttpServer server
        {
            [](const std::shared_ptr<test::TestHttpServer::Connection>& c, const test::TestHttpServer::Request&)
            {
                const std::string body = R"({"x":")" + std::string(65 * 1024 * 1024, 'x') + "\"}";
                c->write(test::TestHttpServer::statusLine(200) + "Content-Type: application/json\r\nContent-Length: " +
                         std::to_string(body.size()) + "\r\nConnection: close\r\n\r\n" + body);
                c->close();
            }
        };

        REQUIRE(server.start());
        io::CurlHttpClient http(test::TestLoop::loop());
        FleetClient c(test::TestLoop::loop(), http);
        UPDRAFT_COMPARE(c.setServer("http://127.0.0.1:" + std::to_string(server.port()), "t"), std::string());
        int status = -1;
        bool empty = false;
        c.request("GET", "/admin/other", {},
                  [&](int s, const Json& o)
                  {
                      status = s;
                      empty = o.object().empty();
                  });
        UPDRAFT_TRY(status != -1, 20000);
        UPDRAFT_COMPARE(status, 0);
        REQUIRE(empty);
    }

    void pollsTheListsAndSaysWhyItCannot()
    {
        Api api;
        REQUIRE(api.server.start());
        io::CurlHttpClient http(test::TestLoop::loop());
        FleetClient c(test::TestLoop::loop(), http);
        int machines = 0, commands = 0, compliance = 0, fleet = 0;
        std::vector<std::pair<bool, std::string>> changes;
        FleetClient::Listener l;
        l.machinesChanged = [&]
        {
            ++machines;
        };

        l.commandsChanged = [&]
        {
            ++commands;
        };

        l.complianceChanged = [&]
        {
            ++compliance;
        };

        l.fleetChanged = [&]
        {
            ++fleet;
        };

        l.connectionChanged = [&](bool on, const std::string& why)
        {
            changes.emplace_back(on, why);
        };

        c.setListener(l);
        UPDRAFT_COMPARE(c.setServer(api.server.baseUrl(), "secret"), std::string());
        c.startPolling(std::chrono::milliseconds(100));
        UPDRAFT_TRY(machines >= 1 && commands >= 1 && compliance >= 1 && fleet >= 1, 5000);
        REQUIRE(c.connected());
        REQUIRE(c.updated().has_value());
        UPDRAFT_COMPARE(c.machines().size(), std::size_t(2));
        UPDRAFT_COMPARE(c.commands()[0]["serial"].asInt(), std::int64_t(3));
        UPDRAFT_COMPARE(c.compliance()["passing"].asInt(), std::int64_t(1));

        {
            std::lock_guard g(api.server.mutex());
            UPDRAFT_COMPARE(api.last.header("authorization"), std::string("Bearer secret"));
        }

        UPDRAFT_TRY(machines >= 2, 5000); // it polls

        api.status = 401;
        UPDRAFT_TRY(!c.connected() && c.problem() == "The server refused the admin token.", 5000);
        api.status = 503;
        UPDRAFT_TRY(c.problem() == "The fleet server had a problem (HTTP 503).", 5000);
        UPDRAFT_COMPARE(c.machines().size(), std::size_t(2)); // the last good lists stay
        c.stopPolling();
        UPDRAFT_COMPARE(changes.front(), (std::pair<bool, std::string>{ true, "" }));
    }

    void serverGoneAndRequest()
    {
        auto api = std::make_unique<Api>();
        REQUIRE(api->server.start());
        io::CurlHttpClient http(test::TestLoop::loop());
        FleetClient c(test::TestLoop::loop(), http);
        REQUIRE(c.setServer(api->server.baseUrl(), "secret").empty());
        int status = -1;
        Json body;
        c.request("POST", "/admin/rules", R"({"rules":[]})",
                  [&](int s, const Json& b)
                  {
                      status = s;
                      body = b;
                  });
        UPDRAFT_TRY(status != -1, 5000);
        UPDRAFT_COMPARE(status, 200);
        REQUIRE(body["saved"].asBool());

        {
            std::lock_guard g(api->server.mutex());
            UPDRAFT_COMPARE(api->last.method, std::string("POST"));
            UPDRAFT_COMPARE(api->last.body, std::string(R"({"rules":[]})"));
        }

        status = -1; // a body that is not JSON reads as {}
        c.request("GET", "/other", {},
                  [&](int s, const Json& b)
                  {
                      status = s;
                      body = b;
                  });
        UPDRAFT_TRY(status != -1, 5000);
        UPDRAFT_COMPARE(body, Json::Object());

        api.reset();
        status = -1;
        c.request("GET", "/admin/machines", {},
                  [&](int s, const Json&)
                  {
                      status = s;
                  });
        UPDRAFT_TRY(status != -1, 10000);
        UPDRAFT_COMPARE(status, 0);
        REQUIRE(!c.connected());
        UPDRAFT_COMPARE(c.problem(), std::string("Can't reach the fleet server."));
    }

    // Destroying the client with requests in flight aborts them: their callbacks never run.
    void destroyedWithCallsInFlight()
    {
        Api api;
        REQUIRE(api.server.start());
        io::CurlHttpClient http(test::TestLoop::loop());
        bool ran = false;

        {
            FleetClient c(test::TestLoop::loop(), http);
            REQUIRE(c.setServer(api.server.baseUrl(), "secret").empty());
            c.request("GET", "/admin/machines", {},
                      [&](int, const Json&)
                      {
                          ran = true;
                      });
        }

        test::Wait::wait(200);
        REQUIRE(!ran);
    }
};

UPDRAFT_CASE(TstFleetClient, addressRules)
UPDRAFT_CASE(TstFleetClient, anAnswerHasALimit)
UPDRAFT_CASE(TstFleetClient, pollsTheListsAndSaysWhyItCannot)
UPDRAFT_CASE(TstFleetClient, serverGoneAndRequest)
UPDRAFT_CASE(TstFleetClient, destroyedWithCallsInFlight)
