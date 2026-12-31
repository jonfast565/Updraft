// libs/fleet_client against a stand-in admin API (TestHttpServer) on curl: the address rules, polling the four lists,
// the problem text for a refused token, a server error and a server that is gone, and request().
#include "support/Test.h"
#include "support/TestHttpServer.h"
#include "support/TestLoop.h"
#include "support/Wait.h"
#include "updraft/fleet_client/FleetClient.h"
#include "updraft/io_curl/CurlHttpClient.h"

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

                const int otherStatus = status;
                std::string body = otherStatus != 200                ? R"({"error":"no"})"
                                   : r.target == "/admin/machines"   ? R"({"machines":[{"id":"m1"},{"id":"m2"}]})"
                                   : r.target == "/admin/commands"   ? R"({"commands":[{"serial":3}]})"
                                   : r.target == "/admin/compliance" ? R"({"passing":1})"
                                   : r.target == "/admin/fleet"      ? R"({"products":{}})"
                                   : r.method == "POST"              ? R"({"saved":true})"
                                                                     : "not json";

                c->write(test::TestHttpServer::statusLine(otherStatus) +
                         "Content-Type: application/json\r\nContent-Length: " + std::to_string(body.size()) +
                         "\r\nConnection: close\r\n\r\n" + body);
                c->close();
            }
        };
    };

    static fleet_client::Session with(const std::string& token)
    {
        fleet_client::Session session;
        session.token = token;

        return session;
    }

    void addressRules()
    {
        io::CurlHttpClient http(test::TestLoop::loop());
        FleetClient client(test::TestLoop::loop(), http);
        const std::string https = "The server address must be an https URL.";

        UPDRAFT_COMPARE(client.setSession("http://fleet.example.com", with("t")), https);
        UPDRAFT_COMPARE(client.setSession("ftp://fleet.example.com", with("t")), https);
        UPDRAFT_COMPARE(client.setSession("not a url", with("t")), https);
        UPDRAFT_COMPARE(client.setSession("https://me:pw@fleet.example.com", with("t")),
                        std::string("The server address must not contain a user name or password."));
        UPDRAFT_COMPARE(client.setSession("https://fleet.example.com", with("a\nb")),
                        std::string("The session token must be a single line."));
        REQUIRE(!client.configured());
        UPDRAFT_COMPARE(client.setSession("http://127.0.0.1:8080", with("t")), std::string());
        UPDRAFT_COMPARE(client.setSession("http://localhost:8080", with("t")), std::string());
        UPDRAFT_COMPARE(client.setSession("https://fleet.example.com", with("t")), std::string());
        REQUIRE(client.configured());

        int status = -1; // unconfigured requests answer at once, with no status
        FleetClient fresh(test::TestLoop::loop(), http);

        const auto done = [&](int s, const Json&)
        {
            status = s;
        };

        fresh.request("GET", "/admin/machines", {}, done);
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
        FleetClient client(test::TestLoop::loop(), http);

        UPDRAFT_COMPARE(client.setSession("http://127.0.0.1:" + std::to_string(server.port()), with("t")),
                        std::string());

        int status = -1;
        bool empty = false;

        const auto done = [&](int s, const Json& o)
        {
            status = s;
            empty = o.object().empty();
        };

        client.request("GET", "/admin/other", {}, done);
        UPDRAFT_TRY(status != -1, 20000);
        UPDRAFT_COMPARE(status, 0);
        REQUIRE(empty);
    }

    void pollsTheListsAndSaysWhyItCannot()
    {
        Api api;

        REQUIRE(api.server.start());

        io::CurlHttpClient http(test::TestLoop::loop());
        FleetClient client(test::TestLoop::loop(), http);
        int machines = 0;
        int commands = 0;
        int compliance = 0;
        int fleet = 0;
        std::vector<std::pair<bool, std::string>> changes;
        FleetClient::Listener listener;

        listener.machinesChanged = [&]
        {
            ++machines;
        };

        listener.commandsChanged = [&]
        {
            ++commands;
        };

        listener.complianceChanged = [&]
        {
            ++compliance;
        };

        listener.fleetChanged = [&]
        {
            ++fleet;
        };

        listener.connectionChanged = [&](bool on, const std::string& why)
        {
            changes.emplace_back(on, why);
        };

        client.setListener(listener);
        UPDRAFT_COMPARE(client.setSession(api.server.baseUrl(), with("secret")), std::string());
        client.startPolling(std::chrono::milliseconds(100));
        UPDRAFT_TRY(machines >= 1 && commands >= 1 && compliance >= 1 && fleet >= 1, 5000);
        REQUIRE(client.connected());
        REQUIRE(client.updated().has_value());
        UPDRAFT_COMPARE(client.machines().size(), std::size_t(2));
        UPDRAFT_COMPARE(client.commands()[0]["serial"].asInt(), std::int64_t(3));
        UPDRAFT_COMPARE(client.compliance()["passing"].asInt(), std::int64_t(1));

        {
            std::lock_guard guard(api.server.mutex());

            UPDRAFT_COMPARE(api.last.header("authorization"), std::string("Bearer secret"));
        }

        UPDRAFT_TRY(machines >= 2, 5000); // it polls

        api.status = 503;
        UPDRAFT_TRY(!client.connected() && client.problem() == "The fleet server had a problem (HTTP 503).", 5000);
        api.status = 401;
        UPDRAFT_TRY(client.problem().starts_with("Your session has ended"), 5000); // and with it the polling
        UPDRAFT_COMPARE(client.machines().size(), std::size_t(2));                 // the last good lists stay
        client.stopPolling();
        UPDRAFT_COMPARE(changes.front(), (std::pair<bool, std::string>{ true, "" }));
    }

    void serverGoneAndRequest()
    {
        auto api = std::make_unique<Api>();

        REQUIRE(api->server.start());

        io::CurlHttpClient http(test::TestLoop::loop());
        FleetClient client(test::TestLoop::loop(), http);

        REQUIRE(client.setSession(api->server.baseUrl(), with("secret")).empty());

        int status = -1;
        Json body;

        const auto done = [&](int s, const Json& b)
        {
            status = s;
            body = b;
        };

        client.request("POST", "/admin/rules", R"({"rules":[]})", done);
        UPDRAFT_TRY(status != -1, 5000);
        UPDRAFT_COMPARE(status, 200);
        REQUIRE(body["saved"].asBool());

        {
            std::lock_guard guard(api->server.mutex());

            UPDRAFT_COMPARE(api->last.method, std::string("POST"));
            UPDRAFT_COMPARE(api->last.body, std::string(R"({"rules":[]})"));
        }

        status = -1; // a body that is not JSON reads as {}

        const auto keepAnswer = [&](int s, const Json& b)
        {
            status = s;
            body = b;
        };

        client.request("GET", "/other", {}, keepAnswer);
        UPDRAFT_TRY(status != -1, 5000);
        UPDRAFT_COMPARE(body, Json::Object());

        api.reset();
        status = -1;

        const auto keepStatus = [&](int s, const Json&)
        {
            status = s;
        };

        client.request("GET", "/admin/machines", {}, keepStatus);
        UPDRAFT_TRY(status != -1, 10000);
        UPDRAFT_COMPARE(status, 0);
        REQUIRE(!client.connected());
        UPDRAFT_COMPARE(client.problem(), std::string("Can't reach the fleet server."));
    }

    // Who changes the password: the server has ended the old session before the new one is here, and a list that was
    // asked for meanwhile hears 401 first. That is no end, unless the password wasn't changed.
    void aSessionThatIsBeingReplacedHasNotEnded()
    {
        for (const bool changed : { true, false })
        {
            std::shared_ptr<test::TestHttpServer::Connection> waiting;

            const auto answer = [](const std::shared_ptr<test::TestHttpServer::Connection>& c, int status)
            {
                const std::string body = R"({"token":"new"})";

                c->write(test::TestHttpServer::statusLine(status) +
                         "Content-Type: application/json\r\nContent-Length: " + std::to_string(body.size()) +
                         "\r\nConnection: close\r\n\r\n" + body);
                c->close();
            };

            const auto serve =
                [&](const std::shared_ptr<test::TestHttpServer::Connection>& c, const test::TestHttpServer::Request& r)
            {
                r.target == "/admin/session/password" ? void(waiting = c) : answer(c, 401);
            };

            test::TestHttpServer server{ serve };

            REQUIRE(server.start());

            io::CurlHttpClient http(test::TestLoop::loop());
            FleetClient client(test::TestLoop::loop(), http);
            int ended = 0;
            FleetClient::Listener listener;

            listener.sessionEnded = [&](const std::string&)
            {
                ++ended;
            };

            client.setListener(listener);

            const std::string base = "http://127.0.0.1:" + std::to_string(server.port());
            fleet_client::Session session;
            session.token = "old";

            UPDRAFT_COMPARE(client.setSession(base, session), std::string());

            bool done = false;

            const auto onPassword = [&](int status, const Json& body)
            {
                if (status == 200)
                {
                    session.token = body["token"].asString();
                    UPDRAFT_COMPARE(client.setSession(base, session), std::string());
                }

                done = true;
            };

            client.request("POST", "/admin/session/password", "{}", onPassword);

            const auto isWaiting = [&]
            {
                const std::lock_guard lock(server.mutex());

                return waiting != nullptr;
            };

            UPDRAFT_TRY(isWaiting(), 20000);

            int list = 0;

            const auto onList = [&](int status, const Json&)
            {
                list = status;
            };

            client.request("GET", "/admin/machines", {}, onList);
            UPDRAFT_TRY(list == 401, 20000);
            UPDRAFT_COMPARE(ended, 0);

            const auto answerAtLast = [&, status = changed ? 200 : 503]
            {
                answer(waiting, status);
            };

            server.run(answerAtLast);
            UPDRAFT_TRY(done, 20000);
            UPDRAFT_COMPARE(ended, changed ? 0 : 1);
            UPDRAFT_COMPARE(client.token(), std::string(changed ? "new" : "old"));

            // Afterwards a 401 counts again.
            list = 0;
            client.request("GET", "/admin/machines", {}, onList);
            UPDRAFT_TRY(list == 401, 20000);
            UPDRAFT_COMPARE(ended, 1);
        }
    }

    // Destroying the client with requests in flight aborts them: their callbacks never run.
    void destroyedWithCallsInFlight()
    {
        Api api;

        REQUIRE(api.server.start());

        io::CurlHttpClient http(test::TestLoop::loop());
        bool ran = false;

        {
            FleetClient client(test::TestLoop::loop(), http);

            REQUIRE(client.setSession(api.server.baseUrl(), with("secret")).empty());

            const auto done = [&](int, const Json&)
            {
                ran = true;
            };

            client.request("GET", "/admin/machines", {}, done);
        }

        test::Wait::wait(200);
        REQUIRE(!ran);
    }
};

UPDRAFT_CASE(TstFleetClient, addressRules)
UPDRAFT_CASE(TstFleetClient, anAnswerHasALimit)
UPDRAFT_CASE(TstFleetClient, pollsTheListsAndSaysWhyItCannot)
UPDRAFT_CASE(TstFleetClient, serverGoneAndRequest)
UPDRAFT_CASE(TstFleetClient, aSessionThatIsBeingReplacedHasNotEnded)
UPDRAFT_CASE(TstFleetClient, destroyedWithCallsInFlight)
