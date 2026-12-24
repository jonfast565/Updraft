// report.live: the line an agent keeps open so that it hears of a command at once. What it does with a wake against a
// scripted server, the fleet server's side with plain polls, then both together on each transport (tst_live has the line).
#include "RootText.h"
#include "AgentFixture.h"
#include "../support/Fetch.h"
#include "../support/FleetServerTest.h"
#include "updraft/agent/WakeLine.h"
#include "updraft/base/Crypto.h"
#include "updraft/fleet/CommandSigner.h"

#include <future>

using namespace updraft;
using namespace updraft::agent;
using namespace agenttest;
using base::Json;
using std::chrono::milliseconds;

namespace {

// Answers what the test says, when it says so.
class ScriptedHttp : public io::HttpClient {
public:
    struct Call : io::HttpCall {
        void abort() override {}
        std::size_t available() const override { return 0; }
        std::string read(std::size_t) override { return {}; }
        bool timedOut() const override { return false; }
    };
    std::vector<io::HttpRequest> asked;
    std::vector<Handlers> open;
    std::shared_ptr<io::HttpCall> send(io::HttpRequest r, Handlers h) override
    {
        asked.push_back(std::move(r));
        open.push_back(std::move(h));
        return std::make_shared<Call>();
    }
    void answer(int status, const std::string &body = {})
    {
        const Handlers h = open.back();
        if (status) h.onResponse({status, {}, {}});
        if (!body.empty()) h.onData(body);
        const base::Error e;
        h.onDone(status ? nullptr : &e);
    }
};

struct Agent {
    io::EventLoop loop;
    ScriptedHttp *http = new ScriptedHttp;
    int serial = 0, wakes = 0, version = 0;
    std::unique_ptr<WakeLine> line;

    Agent()
    {
        WakeLine::Settings s{"http://127.0.0.1/v1/live", "test", [](const std::string &m, const std::string &u, const std::string &b) { return m + " " + u + " " + std::to_string(b.size()); }, {live::Transport::Poll}};
        s.retry = milliseconds(40);
        s.longestRetry = milliseconds(400);
        line = std::make_unique<WakeLine>(loop, std::unique_ptr<io::HttpClient>(http), s, WakeLine::Hooks{
            [this] { Json::Object o; o["after"] = std::int64_t(serial); return o; }, {}, [this] { ++wakes; }});
    }
    void run(int ms)
    {
        loop.after(milliseconds(ms), [this] { loop.stop(); });
        loop.run();
    }
    void tell() { http->answer(200, R"({"topics":{"commands":")" + std::to_string(++version) + "\"}}"); }
    std::size_t asked() const { return http->asked.size(); }
};

const std::string kMachine(32, 'a'), kOther(32, 'b');

struct Server {
    FleetServer server{[] {
        FleetServer::Options o;
        o.http.maxRequest = 256 * 1024;
        o.adminToken = "admin";
        return o;
    }()};
    test::Operator key = test::Operator::everything();

    Server()
    {
        std::string err;
        REQUIRE_MESSAGE(FleetServerTest::start(server, &err), err);
    }
    std::string url() const { return "http://127.0.0.1:" + std::to_string(server.port()); }
    // A request on a thread of its own, which has reached the server when this returns.
    std::future<test::Fetch::Answer> wait(const Json &body, int ms = 15000) const
    {
        auto f = std::async(std::launch::async, [this, text = body.dump(), ms] {
            io::HttpRequest r;
            r.method = "POST";
            r.url = url() + "/v1/live";
            r.body = text;
            return test::Fetch::run(std::move(r), ms);
        });
        f.wait_for(milliseconds(300));
        return f;
    }
    static Json asks(const std::string &machine, const Json &after = Json(Json::Object{})) { return Json().set("machine", machine).set("after", after).set("topics", Json().set("commands", "")); }
    static fleet::Command command(std::int64_t serial, const std::string &machine)
    {
        fleet::Command c;
        c.id = "cmd-" + std::to_string(serial);
        c.serial = serial;
        c.issued = base::Time::now() - std::chrono::seconds(30);
        c.expires = c.issued + std::chrono::hours(1);
        c.action = fleet::CommandAction::CheckNow;
        c.machines = {machine};
        return c;
    }
    std::string push(const fleet::Command &c, const test::Operator &by) const
    {
        const std::string e = test::Operators::sign(c, by);
        const auto a = test::Fetch::run("POST", url() + "/admin/commands", "admin", e);
        REQUIRE_MESSAGE(a.status == 200, a.body);
        return e;
    }
    std::string push(const fleet::Command &c) const { return push(c, key); }
};

bool ready(std::future<test::Fetch::Answer> &f, int ms) { return f.wait_for(milliseconds(ms)) == std::future_status::ready; }
bool saysWake(const test::Fetch::Answer &a) { return a.status == 200 && !(*Json::parse(a.body))["topics"]["commands"].asString().empty(); }

} // namespace

class TstWake {
public:
    void theAddressComesFromTheReports()
    {
        UPDRAFT_COMPARE(WakeLine::urlFor("https://f.example.com:8444/v1/report"), std::string("https://f.example.com:8444/v1/live"));
        UPDRAFT_COMPARE(WakeLine::urlFor("https://f.example.com/fleet/v1/report"), std::string("https://f.example.com/fleet/v1/live"));
        UPDRAFT_COMPARE(WakeLine::urlFor("https://f.example.com/r"), std::string());
        const auto config = [](const std::string &report) {
            std::string why;
            const auto c = AgentConfig::fromJson(R"({"policy_repo":"a/b","root_certificate":")" UPDRAFT_TEST_ROOT R"(","report":{)" + report + "}}", &why);
            return c ? std::string(c->report.live ? "live" : "off") : why;
        };
        UPDRAFT_COMPARE(config(R"("url":"https://f.example.com/v1/report","commands":true)"), std::string("off"));
        UPDRAFT_COMPARE(config(R"("url":"https://f.example.com/v1/report","commands":true,"live":true)"), std::string("live"));
        REQUIRE(base::Text::contains(config(R"("url":"https://f.example.com/v1/report","live":true)"), "report.commands"));
        REQUIRE(base::Text::contains(config(R"("url":"https://f.example.com/r","commands":true,"live":true)"), "/v1/report"));
    }

    void theOwnerSaysWhichTransports()
    {
        const auto read = [](const std::string &live) {
            std::string why;
            const auto c = AgentConfig::fromJson(R"({"policy_repo":"a/b","root_certificate":")" UPDRAFT_TEST_ROOT R"(","report":{"url":"https://f.example.com/v1/report","commands":true,"live":)" + live + "}}", &why);
            return c ? std::to_string(c->report.live) + std::to_string(c->report.liveTransports.size()) : why;
        };
        UPDRAFT_COMPARE(read("true"), std::string("13"));
        UPDRAFT_COMPARE(read(R"(["poll"])"), std::string("11"));
        UPDRAFT_COMPARE(read("[]"), std::string("00"));
        REQUIRE(base::Text::contains(read(R"(["pigeon"])"), "report.live"));
        REQUIRE(base::Text::contains(read("1"), "report.live"));
    }

    void aWakeMakesOneReport()
    {
        Agent a;
        a.line->start();
        UPDRAFT_COMPARE(a.asked(), std::size_t(1));
        UPDRAFT_COMPARE(a.http->asked[0].header("Authorization"), "POST http://127.0.0.1/v1/live " + std::to_string(a.http->asked[0].body.size()));   // made for this request
        a.line->reported(true);                       // an ordinary report meanwhile changes nothing
        a.tell();
        a.run(30);
        UPDRAFT_COMPARE(a.wakes, 1);
        a.run(250);
        a.tell();                                     // another command while that report is under way
        a.run(250);
        UPDRAFT_COMPARE(a.wakes, 1);
        a.serial = 7;                                 // it brought a command
        a.line->reported(true);
        a.run(30);
        UPDRAFT_COMPARE(a.wakes, 2);
        a.serial = 8;
        a.line->reported(true);
        a.run(30);
        UPDRAFT_COMPARE(a.wakes, 2);
        REQUIRE(base::Text::contains(a.http->asked.back().body, R"("commands":"2")"));   // it says what it was told last
    }

    // A report that did not get through is made again: the server will not say it twice.
    void aFailedReportIsRepeated()
    {
        Agent a;
        a.line->start();
        a.tell();
        a.run(20);
        a.line->reported(false);
        a.run(90);
        UPDRAFT_COMPARE(a.wakes, 2);
    }

    // A server that always has news (or a command this agent cannot take) must not make it spin.
    void aWakeWithNothingNewBacksOff()
    {
        Agent a;
        a.line->start();
        const auto until = std::chrono::steady_clock::now() + milliseconds(1200);
        std::size_t answered = 0;
        int reported = 0;
        while (std::chrono::steady_clock::now() < until) {
            if (a.asked() > answered) { answered = a.asked(); a.tell(); }
            a.run(2);
            if (a.wakes > reported) { reported = a.wakes; a.line->reported(true); }
        }
        REQUIRE_MESSAGE((a.wakes >= 2 && a.wakes <= 9), a.wakes);
    }

    void theServerHoldsUntilACommandIsForThatMachine()
    {
        Server s;
        auto mine = s.wait(Server::asks(kMachine));
        REQUIRE(!ready(mine, 0));
        s.push(Server::command(5, kOther));
        REQUIRE(!ready(mine, 300));
        const auto began = std::chrono::steady_clock::now();
        s.push(Server::command(6, kMachine));
        REQUIRE(ready(mine, 3000));
        REQUIRE(std::chrono::steady_clock::now() - began < std::chrono::seconds(2));
        const auto a = mine.get();
        REQUIRE_MESSAGE(saysWake(a), a.body);
        REQUIRE(!base::Text::contains(a.body, "cmd-6"));           // it says nothing about the command
        auto late = s.wait(Server::asks(kMachine));                // queued before it asked
        REQUIRE((ready(late, 3000) && saysWake(late.get())));
        auto seen = s.wait(Server::asks(kMachine, Json().set(s.key.id(), 6)), 1000);
        REQUIRE(!ready(seen, 300));
        UPDRAFT_COMPARE(seen.get().status, 0);                     // held until the client gave up
    }

    // What a report would not bring must not wake either, or the two would go round for ever.
    void whatAReportWouldLeaveOutDoesNotWake()
    {
        Server s;
        const std::string envelope = s.push(Server::command(5, kMachine));
        Json refused = Json::Array{};
        refused.push(base::Crypto::sha256Hex(Json::parse(envelope)->dump()));
        auto w = s.wait(Server::asks(kMachine).set("refused", refused), 1000);
        REQUIRE(!ready(w, 300));
        (void)w.get();
    }

    void wrongRequestsAreRefused()
    {
        Server s;
        const auto post = [&](const std::string &token, const std::string &body) { return test::Fetch::run("POST", s.url() + "/v1/live", token, body).status; };
        UPDRAFT_COMPARE(post("nope", Server::asks(kMachine).dump()), 401);
        // a line is for the machine that signed for it
        UPDRAFT_COMPARE(post("Updraft-Machine junk", Server::asks(kMachine).dump()), 401);
        UPDRAFT_COMPARE(post("", "junk"), 400);
        UPDRAFT_COMPARE(post("", R"({"topics":7})"), 400);
        UPDRAFT_COMPARE(post("", R"({"machine":"../etc"})"), 200);   // told that its line is over
        UPDRAFT_COMPARE(test::Fetch::run("GET", s.url() + "/v1/live", "").status, 426);
    }

    void oneMachineHasOnePlace()
    {
        Server s;
        auto first = s.wait(Server::asks(kMachine));
        auto second = s.wait(Server::asks(kMachine));
        REQUIRE(ready(first, 3000));
        REQUIRE(!saysWake(first.get()));
        s.push(Server::command(5, kMachine));
        REQUIRE((ready(second, 3000) && saysWake(second.get())));
    }

    void theServerStopsWithAgentsWaiting()
    {
        auto s = std::make_unique<Server>();
        auto w = s->wait(Server::asks(kMachine));
        const auto began = std::chrono::steady_clock::now();
        s.reset();
        REQUIRE(ready(w, 3000));
        UPDRAFT_COMPARE(w.get().status, 0);
        REQUIRE(std::chrono::steady_clock::now() - began < std::chrono::seconds(3));
    }

    // The whole way: an agent whose next report is hours away takes each command at once.
    void anAgentHearsOfCommandsAtOnce_data()
    {
        test::Rows::column("transport");
        for (const auto t : live::Transports::all()) test::Rows::newRow(live::Transports::name(t)) << int(t);
    }
    void anAgentHearsOfCommandsAtOnce()
    {
        UPDRAFT_FETCH(int, transport);
        Server s;
        Fixture f;
        REQUIRE(f.init());
        std::string why;
        f.publish("1.0.0", f.makePackage("1.0.0", {{"app.txt", "one"}}, &why));
        f.setPolicy(1, "1.0.0");
        AgentConfig cfg = f.config();
        cfg.checkIntervalMinutes = 240;
        cfg.report.url = s.url() + "/v1/report";
        ::updraft::test::TestMachines::letIn(s.server, cfg.stateDir);
        cfg.report.state = false;
        cfg.report.commands = cfg.report.live = true;
        cfg.report.liveTransports = {live::Transport(transport)};
        const std::string me = agenttest::Fixture::machineHash(cfg);
        TestEngine e(cfg);
        REQUIRE_MESSAGE(e.start(&why), why);
        REQUIRE(runUntilIdle(e));
        test::Wait::wait(500);
        for (int serial = 5; serial < 8; ++serial) {
            const auto began = std::chrono::steady_clock::now();
            s.push(Server::command(serial, me), f.publisher);
            UPDRAFT_TRY_COMPARE(f.lastSerial(e.db()), std::int64_t(serial), 4000);
            REQUIRE(std::chrono::steady_clock::now() - began < std::chrono::seconds(3));
        }
    }
};

UPDRAFT_CASE(TstWake, theAddressComesFromTheReports)
UPDRAFT_CASE(TstWake, theOwnerSaysWhichTransports)
UPDRAFT_CASE(TstWake, aWakeMakesOneReport)
UPDRAFT_CASE(TstWake, aFailedReportIsRepeated)
UPDRAFT_CASE(TstWake, aWakeWithNothingNewBacksOff)
UPDRAFT_CASE(TstWake, theServerHoldsUntilACommandIsForThatMachine)
UPDRAFT_CASE(TstWake, whatAReportWouldLeaveOutDoesNotWake)
UPDRAFT_CASE(TstWake, wrongRequestsAreRefused)
UPDRAFT_CASE(TstWake, oneMachineHasOnePlace)
UPDRAFT_CASE(TstWake, theServerStopsWithAgentsWaiting)
UPDRAFT_DATA_CASE(TstWake, anAgentHearsOfCommandsAtOnce)
