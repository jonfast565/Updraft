#include "support/Test.h"
#include "support/TestLoop.h"
#include "support/Wait.h"
#include "updraft/base/Text.h"
#include "updraft/client/AgentClient.h"
#include "updraft/client/TrayState.h"
#include "updraft/client/TrayText.h"
#include "updraft/ipc/Server.h"

#include <string>
#ifdef _WIN32
#include <process.h>
#define getpid _getpid
#else
#include <unistd.h>
#endif

using namespace updraft;
using namespace updraft::client;
using base::Json;

class TstClient
{
public:
    static Json parse(const char* text) { return *Json::parse(text); }

    void trayStateTable()
    {
        const Json none = Json::Array();

        UPDRAFT_COMPARE(TrayText::stateFor(false, Json::Object(), none), TrayState::Offline);
        UPDRAFT_COMPARE(TrayText::stateFor(true, parse(R"({"state":"idle"})"), none), TrayState::Idle);
        UPDRAFT_COMPARE(TrayText::stateFor(true, parse(R"({"state":"working"})"), none), TrayState::Working);
        UPDRAFT_COMPARE(TrayText::stateFor(true, parse(R"({"state":"checking","checking":true})"), none),
                        TrayState::Checking);
        UPDRAFT_COMPARE(TrayText::stateFor(true, parse(R"({"state":"idle","paused":true})"), none), TrayState::Paused);
        UPDRAFT_COMPARE(TrayText::stateFor(true, parse(R"({"state":"idle","lastCheckError":"boom"})"), none),
                        TrayState::Error);
        UPDRAFT_COMPARE(TrayText::stateFor(true, parse(R"({"state":"idle"})"), parse(R"([{"action":"upgrade"}])")),
                        TrayState::UpdateAvailable);
        UPDRAFT_COMPARE(TrayText::stateFor(true, parse(R"({"state":"idle"})"), parse(R"([{"action":"none"}])")),
                        TrayState::Idle);
        UPDRAFT_COMPARE(
            TrayText::stateFor(true, parse(R"({"state":"idle"})"), parse(R"([{"action":"none","pending":{}}])")),
            TrayState::UpdateAvailable);

        // an active job outranks "update available"
        UPDRAFT_COMPARE(TrayText::stateFor(true, parse(R"({"state":"working"})"), parse(R"([{"action":"upgrade"}])")),
                        TrayState::Working);
    }

    void formatting()
    {
        UPDRAFT_COMPARE(base::Text::bytesIec(0), std::string("0 B"));
        UPDRAFT_COMPARE(base::Text::bytesIec(1536), std::string("1.50 KiB"));
        UPDRAFT_COMPARE(base::Text::bytesIec(5.0 * 1024 * 1024), std::string("5.00 MiB"));
        UPDRAFT_COMPARE(base::Text::bytesIec(250.0 * 1024 * 1024 * 1024), std::string("250.0 GiB"));
        UPDRAFT_COMPARE(TrayText::humanEta(-1), std::string("--"));
        UPDRAFT_COMPARE(TrayText::humanEta(42.2), std::string("43 s"));
        UPDRAFT_COMPARE(TrayText::humanEta(125), std::string("2 min 5 s"));
        UPDRAFT_COMPARE(TrayText::humanEta(7260), std::string("2 h 1 min"));
    }

    void tooltipShowsRateAndEta()
    {
        UPDRAFT_COMPARE(TrayText::tooltip(TrayState::Idle, parse(R"({"nothingPublished":true})"), Json::Object()),
                        std::string("Updraft: nothing published yet"));

        const Json dl = parse(
            R"({"kind":"update","product":"acme","version":"2.0.0","progress":0.25,"phase":"download","rate":1048576.0,"eta":30.0})");

        UPDRAFT_COMPARE(
            TrayText::tooltip(TrayState::Working, Json::Object(), dl),
            std::string(
                "Updraft: update acme 2.0.0 (25%) · 1.00 MiB/s · download ETA 30 s")); // no whole-job estimate yet

        const Json withTime = parse(
            R"({"kind":"update","product":"acme","version":"2.0.0","progress":0.5,"phase":"install","elapsed":14.0,"remaining":75.0})");

        UPDRAFT_COMPARE(TrayText::tooltip(TrayState::Working, Json::Object(), withTime),
                        std::string("Updraft: update acme 2.0.0 (50%) · about 1:15 left"));
        UPDRAFT_COMPARE(TrayText::progressTimeText(withTime), std::string("0:14 elapsed · about 1:15 left"));
        UPDRAFT_COMPARE(TrayText::progressTimeText(parse(R"({"elapsed":3.0,"remaining":-1.0})")),
                        std::string("0:03 elapsed"));
        UPDRAFT_COMPARE(TrayText::progressTimeText(Json::Object()), std::string());
        UPDRAFT_COMPARE(TrayText::progressTimeText(parse(R"({"elapsed":3.0,"remaining":0.4,"progress":0.6})")),
                        std::string("0:03 elapsed"));
        UPDRAFT_COMPARE(TrayText::progressTimeText(parse(R"({"elapsed":3.0,"remaining":0.4,"progress":0.95})")),
                        std::string("0:03 elapsed · almost done"));
        UPDRAFT_COMPARE(
            TrayText::tooltip(TrayState::Error, parse(R"({"lastCheckError":"no network"})"), Json::Object()),
            std::string("Updraft: no network"));
        REQUIRE(
            base::Text::contains(TrayText::tooltip(TrayState::Offline, Json::Object(), Json::Object()), "not running"));
    }

    void offlineClientReportsFailuresInsteadOfCrashing()
    {
        AgentClient client(test::TestLoop::loop(), { "updraft-no-such-socket" });

        client.setRetry(std::chrono::milliseconds(50));

        int failed = 0;
        AgentClient::Listener listener;

        listener.requestFailed = [&](const std::string&, const std::string&)
        {
            ++failed;
        };

        client.setListener(listener);
        client.start();
        client.checkNow();
        UPDRAFT_COMPARE(failed, 1);
        REQUIRE(!client.connected());
        UPDRAFT_COMPARE(client.trayState(), TrayState::Offline);
        test::Wait::wait(200); // retries must not crash or connect
        REQUIRE(!client.connected());
    }

    // Against a server on the same loop: the client connects, fills its caches, follows events, and reconnects after
    // the server comes back.
    void followsTheAgentAndReconnects()
    {
        const std::string name = "updraft-tst-client-" + std::to_string(::getpid());
        std::unique_ptr<ipc::Server> server;
        int lastJob = 0;
        std::int64_t asked = 0;

        const auto listen = [&]
        {
            const auto answerCall = [&](const std::string& m, const Json& p)
            {
                if (m == "status")
                {
                    return ipc::Reply::ok(parse(R"({"state":"idle"})"));
                }

                if (m == "listProducts")
                {
                    return ipc::Reply::ok(parse(R"({"products":[{"name":"acme","action":"upgrade"}]})"));
                }

                if (m == "history")
                {
                    asked = p["limit"].asInt();
                }

                if (m == "history")
                {
                    return ipc::Reply::ok(parse(R"({"events":[{"msg":"hi"}]})"));
                }

                if (m == "jobs")
                {
                    return ipc::Reply::ok(parse(R"({"jobs":[{"job":1}]})"));
                }

                if (m == "cancel")
                {
                    lastJob = int(p["job"].asInt());
                    return ipc::Reply::ok();
                }

                return ipc::Reply::fail("unknown method");
            };

            server = std::make_unique<ipc::Server>(test::TestLoop::loop(), answerCall);

            std::string err;

            REQUIRE_MESSAGE(server->listen(name, false, &err), err.c_str());
        };

        listen();

        AgentClient client(test::TestLoop::loop(), { name });

        client.setRetry(std::chrono::milliseconds(50));

        int connections = 0;
        int finished = 0;
        int products = 0;
        std::vector<std::string> failures;
        AgentClient::Listener listener;

        listener.connectionChanged = [&](bool on)
        {
            connections += on ? 1 : -1;
        };

        listener.productsChanged = [&]
        {
            ++products;
        };

        listener.jobFinished = [&](const Json& r)
        {
            finished += r["ok"].asBool();
        };

        listener.requestFailed = [&](const std::string& m, const std::string& e)
        {
            failures.push_back(m + ": " + e);
        };

        client.setListener(listener);
        client.start();
        UPDRAFT_TRY(client.connected() && client.jobs().size() == 1 && client.history().size() == 1 && products == 1,
                    5000);
        UPDRAFT_COMPARE(client.trayState(), TrayState::UpdateAvailable);
        client.cancel(7);
        client.checkNow(); // not handled by this server: reported
        UPDRAFT_TRY(lastJob == 7 && failures.size() == 1, 5000);
        UPDRAFT_COMPARE(failures[0], std::string("checkNow: unknown method"));

        server->broadcast("jobProgress", parse(R"({"job":2,"progress":0.5,"elapsed":1.0})"));
        UPDRAFT_TRY(client.progress()["job"].asInt() == 2, 5000);
        test::Wait::wait(30);
        REQUIRE(client.progressNow()["elapsed"].asNumber() > 1.0); // moved on by the time since it came
        server->broadcast("jobFinished", parse(R"({"job":2,"ok":true})"));
        UPDRAFT_TRY(finished == 1 && client.progress().size() == 0, 5000);

        // a longer history stays longer when an event has it read again
        UPDRAFT_COMPARE(asked, 200);
        client.loadHistory(1000);
        UPDRAFT_TRY(asked == 1000, 5000);
        asked = 0;
        server->broadcast("log", Json::Object());
        UPDRAFT_TRY(asked == 1000, 5000);

        const int before = products;

        server.reset();
        UPDRAFT_TRY(!client.connected() && connections == 0, 5000);
        REQUIRE((client.products().size() == 0 && client.jobs().size() == 0 &&
                 client.history().size() == 0)); // nothing old stays on show
        UPDRAFT_COMPARE(products, before + 1);   // and the views hear of it
        UPDRAFT_COMPARE(client.trayState(), TrayState::Offline);
        listen();
        UPDRAFT_TRY(client.connected() && connections == 1, 5000);
    }

    // A listener may destroy the client from inside a callback.
    void listenerMayDestroyTheClient()
    {
        const std::string name = "updraft-tst-client-d-" + std::to_string(::getpid());

        const auto handler = [](const std::string&, const Json&)
        {
            return ipc::Reply::ok();
        };

        ipc::Server server(test::TestLoop::loop(), handler);

        REQUIRE(server.listen(name, false, nullptr));

        auto client = std::make_unique<AgentClient>(test::TestLoop::loop(), std::vector<std::string>{ name });
        AgentClient::Listener listener;

        listener.connectionChanged = [&](bool)
        {
            client.reset();
        };

        client->setListener(listener);
        client->start();
        REQUIRE(!client);
        test::Wait::wait(50); // nothing it had set up runs afterwards
    }
};

UPDRAFT_CASE(TstClient, trayStateTable)
UPDRAFT_CASE(TstClient, formatting)
UPDRAFT_CASE(TstClient, tooltipShowsRateAndEta)
UPDRAFT_CASE(TstClient, offlineClientReportsFailuresInsteadOfCrashing)
UPDRAFT_CASE(TstClient, followsTheAgentAndReconnects)
UPDRAFT_CASE(TstClient, listenerMayDestroyTheClient)
