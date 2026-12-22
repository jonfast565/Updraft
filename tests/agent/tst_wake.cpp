// report.live: the request an agent keeps open so that it hears of a command at once. The agent's side against a scripted
// server, the fleet server's side with plain requests, then both together.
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

struct Line {
    io::EventLoop loop;
    ScriptedHttp *http = new ScriptedHttp;
    int serial = 0, wakes = 0;
    bool allowed = true;
    std::unique_ptr<WakeLine> line;

    explicit Line(milliseconds healthy = std::chrono::hours(1))
    {
        WakeLine::Settings s{"http://127.0.0.1/v1/wait", "tok", "test"};
        s.retry = milliseconds(40);
        s.longestRetry = milliseconds(400);
        s.healthy = healthy;
        line = std::make_unique<WakeLine>(loop, std::unique_ptr<io::HttpClient>(http), s, WakeLine::Hooks{
            [this] { Json::Object o; o["after"] = std::int64_t(serial); return o; }, [this] { return allowed; }, [this] { ++wakes; }});
    }
    void run(int ms)
    {
        loop.after(milliseconds(ms), [this] { loop.stop(); });
        loop.run();
    }
    std::size_t asked() const { return http->asked.size(); }
};

const std::string kMachine(32, 'a'), kOther(32, 'b');

struct Server {
    FleetServer server{[] {
        FleetServer::Options o;
        o.http.maxRequest = 256 * 1024;
        o.reportToken = "agents";
        o.adminToken = "admin";
        return o;
    }()};
    base::Crypto::KeyPair key = base::Crypto::generateKeyPair();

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
            r.url = url() + "/v1/wait";
            r.body = text;
            r.setHeader("Authorization", "Bearer agents");
            return test::Fetch::run(std::move(r), ms);
        });
        f.wait_for(milliseconds(300));
        return f;
    }
    static Json asks(const std::string &machine, std::int64_t after = 0) { return Json().set("machine", machine).set("after", after); }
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
    std::string push(const fleet::Command &c, const std::string &secret) const
    {
        const std::string e = fleet::CommandSigner::sign(c, std::string_view(secret));
        const auto a = test::Fetch::run("POST", url() + "/admin/commands", "admin", e);
        REQUIRE_MESSAGE(a.status == 200, a.body);
        return e;
    }
    std::string push(const fleet::Command &c) const { return push(c, key.secretKey); }
};

bool ready(std::future<test::Fetch::Answer> &f, int ms) { return f.wait_for(milliseconds(ms)) == std::future_status::ready; }
bool saysWake(const test::Fetch::Answer &a) { return a.status == 200 && (*Json::parse(a.body))["wake"].asBool(false); }

} // namespace

class TstWake {
public:
    void theAddressComesFromTheReports()
    {
        UPDRAFT_COMPARE(WakeLine::urlFor("https://f.example.com:8444/v1/report"), std::string("https://f.example.com:8444/v1/wait"));
        UPDRAFT_COMPARE(WakeLine::urlFor("https://f.example.com/fleet/v1/report"), std::string("https://f.example.com/fleet/v1/wait"));
        UPDRAFT_COMPARE(WakeLine::urlFor("https://f.example.com/r"), std::string());
        const auto config = [](const std::string &report) {
            std::string why;
            const auto c = AgentConfig::fromJson(R"({"policy_repo":"a/b","public_key":"k","report":{)" + report + "}}", &why);
            return c ? std::string(c->report.live ? "live" : "off") : why;
        };
        UPDRAFT_COMPARE(config(R"("url":"https://f.example.com/v1/report","commands":true)"), std::string("off"));
        UPDRAFT_COMPARE(config(R"("url":"https://f.example.com/v1/report","commands":true,"live":true)"), std::string("live"));
        REQUIRE(base::Text::contains(config(R"("url":"https://f.example.com/v1/report","live":true)"), "report.commands"));
        REQUIRE(base::Text::contains(config(R"("url":"https://f.example.com/r","commands":true,"live":true)"), "/v1/report"));
    }

    void aWakeMakesOneReportThenItAsksAgain()
    {
        Line l;
        l.line->start();
        UPDRAFT_COMPARE(l.asked(), std::size_t(1));
        UPDRAFT_COMPARE(l.http->asked[0].header("Authorization"), std::string("Bearer tok"));
        l.line->reported(true);                       // an ordinary report meanwhile changes nothing
        UPDRAFT_COMPARE(l.asked(), std::size_t(1));
        l.http->answer(200, R"({"ok":true,"wake":true})");
        l.run(30);
        UPDRAFT_COMPARE(l.wakes, 1);
        UPDRAFT_COMPARE(l.asked(), std::size_t(1));   // not before the report is over
        l.serial = 7;                                 // it brought a command
        l.line->reported(true);
        UPDRAFT_COMPARE(l.asked(), std::size_t(2));
        UPDRAFT_COMPARE(l.http->asked[1].body, std::string(R"({"after":7})"));
    }

    // A server that always says "wake" (or a command this agent cannot take) must not make it spin.
    void aWakeWithNothingNewBacksOff()
    {
        Line l;
        l.line->start();
        const auto until = std::chrono::steady_clock::now() + milliseconds(900);
        while (std::chrono::steady_clock::now() < until) {
            if (l.http->open.size() > std::size_t(l.wakes)) l.http->answer(200, R"({"wake":true})");
            l.run(2);
            if (std::size_t(l.wakes) == l.http->open.size()) l.line->reported(true);
        }
        REQUIRE_MESSAGE((l.wakes >= 2 && l.wakes <= 9), l.wakes);
    }

    void failuresBackOffAndACutLineDoesNot()
    {
        Line bad;
        bad.line->start();
        std::size_t answered = 0;
        for (int i = 0; i < 90; ++i) {
            bad.run(5);
            if (bad.http->open.size() > answered) { ++answered; bad.http->answer(answered % 2 ? 503 : 0); }
        }
        REQUIRE_MESSAGE((bad.asked() >= 2 && bad.asked() <= 8), bad.asked());
        Line old;
        old.line->start();
        old.http->answer(404);
        old.run(600);
        UPDRAFT_COMPARE(old.asked(), std::size_t(1));
        Line cut(milliseconds(20));                   // the time it was open counts, not how it ended
        cut.line->start();
        cut.run(30);
        cut.http->answer(0);
        cut.run(1100);
        UPDRAFT_COMPARE(cut.asked(), std::size_t(2));
        Line metered;
        metered.allowed = false;
        metered.line->start();
        metered.run(50);
        UPDRAFT_COMPARE(metered.asked(), std::size_t(0));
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
        auto seen = s.wait(Server::asks(kMachine, 6), 1000);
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
        const auto post = [&](const std::string &token, const std::string &body) { return test::Fetch::run("POST", s.url() + "/v1/wait", token, body).status; };
        UPDRAFT_COMPARE(post("nope", Server::asks(kMachine).dump()), 401);
        UPDRAFT_COMPARE(post("", Server::asks(kMachine).dump()), 401);
        UPDRAFT_COMPARE(post("agents", "junk"), 400);
        UPDRAFT_COMPARE(post("agents", R"({"machine":"../etc"})"), 400);
        UPDRAFT_COMPARE(test::Fetch::run("GET", s.url() + "/v1/wait", "agents").status, 405);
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
    void anAgentHearsOfCommandsAtOnce()
    {
        Server s;
        Fixture f;
        REQUIRE(f.init());
        std::string why;
        f.publish("1.0.0", f.makePackage("1.0.0", {{"app.txt", "one"}}, &why));
        f.setPolicy(1, "1.0.0");
        AgentConfig cfg = f.config();
        cfg.checkIntervalMinutes = 240;
        cfg.report.url = s.url() + "/v1/report";
        cfg.report.token = "agents";
        cfg.report.state = false;
        cfg.report.commands = cfg.report.live = true;
        const std::string me = base::Crypto::sha256Hex(cfg.publicKey + '|' + cfg.machineId).substr(0, 32);
        TestEngine e(cfg);
        REQUIRE_MESSAGE(e.start(&why), why);
        REQUIRE(runUntilIdle(e));
        test::Wait::wait(500);
        for (int serial = 5; serial < 8; ++serial) {
            const auto began = std::chrono::steady_clock::now();
            s.push(Server::command(serial, me), f.keys.secretKey);
            UPDRAFT_TRY_COMPARE(e.db().setting("command.serial"), std::to_string(serial), 4000);
            REQUIRE(std::chrono::steady_clock::now() - began < std::chrono::seconds(3));
        }
    }
};

UPDRAFT_CASE(TstWake, theAddressComesFromTheReports)
UPDRAFT_CASE(TstWake, aWakeMakesOneReportThenItAsksAgain)
UPDRAFT_CASE(TstWake, aWakeWithNothingNewBacksOff)
UPDRAFT_CASE(TstWake, failuresBackOffAndACutLineDoesNot)
UPDRAFT_CASE(TstWake, theServerHoldsUntilACommandIsForThatMachine)
UPDRAFT_CASE(TstWake, whatAReportWouldLeaveOutDoesNotWake)
UPDRAFT_CASE(TstWake, wrongRequestsAreRefused)
UPDRAFT_CASE(TstWake, oneMachineHasOnePlace)
UPDRAFT_CASE(TstWake, theServerStopsWithAgentsWaiting)
UPDRAFT_CASE(TstWake, anAgentHearsOfCommandsAtOnce)
