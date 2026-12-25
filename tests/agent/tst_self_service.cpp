// What whoever sits at a machine sees and does there for themselves (SelfService), through the socket ordinary users reach.
#include "AgentFixture.h"
#include "IpcPeers.h"
#include "updraft/agent/PortalEndpoint.h"
#include "updraft/agent/HelpKeeper.h"
#include "updraft/agent/SelfService.h"

#include "RootText.h"

#include <atomic>
#include <mutex>

using updraft::base::Json;
using updraft::test::Wait;
using updraft::HelpRequest;
using updraft::HelpState;

namespace {

using updraft::manage::Service;
using updraft::manage::ServiceState;

// A machine with three services that writes down what it was told.
struct Services {
    std::mutex lock;
    std::vector<std::string> told;
    std::string answer;
    class Machine : public updraft::manage::Machine {
    public:
        explicit Machine(Services &s) : m_s(s) {}
        Found<Service> services() override { return {{}, {{"cups", "Printing", ServiceState::Running}, {"ssh", "Secure Shell", ServiceState::Running}, {"nginx", "Web", ServiceState::Failed}}}; }
        Found<updraft::manage::Process> processes() override { return {}; }
        Found<std::string> sources() override { return {}; }
        std::string act(updraft::manage::ServiceOp op, const std::string &name) override
        {
            const std::lock_guard l(m_s.lock);
            m_s.told.push_back(std::string(updraft::manage::Words::of(op)) + ' ' + name);
            return m_s.answer;
        }
        std::string end(std::uint64_t, std::uint64_t, bool) override { return {}; }
        std::string log(const updraft::manage::LogFilter &, const Sink &) override { return {}; }

    private:
        Services &m_s;
    };
    updraft::manage::Machine::Make make() { return [this](const auto &) { return std::make_unique<Machine>(*this); }; }
};

struct Desk {
    Fixture f;
    AgentConfig cfg;
    std::unique_ptr<TestService> svc;
    updraft::manage::Machine::Make machine;
    std::unique_ptr<updraft::test::IpcSession> c;

    Desk()
    {
        REQUIRE(f.init());
        cfg = f.config();
        cfg.products.clear();
        cfg.portal.enabled = false;
    }
    void start(const BackgroundFact<updraft::DiskReport>::Collect &disks = [](const auto &) { return Desk::twoDisks(); })
    {
        c.reset();
        svc.reset();
        svc = std::make_unique<TestService>(cfg, machine);
        svc->engine().setDiskCollector(disks);
        std::string why;
        REQUIRE_MESSAGE(svc->start(&why), why);
        REQUIRE(svc->portalEndpoint());
        c = std::make_unique<updraft::test::IpcSession>(updraft::test::TestLoop::loop());
        REQUIRE_MESSAGE(c->connectTo(ipc::Client::portalName(cfg.ipcName)), c->error());
    }
    static updraft::DiskReport twoDisks()
    {
        updraft::DiskReport r;
        r.add("/", true, 100, 95);
        r.disks = {{"sda", "Fast disk", 931, updraft::DiskReport::Health::Failing, {}}};
        return r;
    }
    Json health() { return c->callSync("health").result; }
    Json known()
    {
        Json h;
        CHECK(Wait::waitFor([&] { h = health(); return h["at"].isString(); }, 20000));
        return h;
    }
};

} // namespace

class TstSelfService {
public:
    void healthIsFoundOutWhenAsked()
    {
        Desk d;
        d.cfg.report.disks = false;
        std::atomic<int> looked = 0;
        d.start([&](const auto &) { ++looked; return Desk::twoDisks(); });
        CHECK_EQ(looked.load(), 0);
        const Json first = d.health();
        CHECK((first["looking"].asBool() && !first.contains("disks")));     // answered at once
        const Json h = d.known();
        CHECK(d.c->heard("healthChanged"));
        CHECK_EQ(h["disks"]["disks"][0]["health"].asString(), "failing");
        CHECK_EQ(h["disks"]["volumes"][0]["used_gb"].asNumber(), 95.0);
        CHECK((h["memory"]["total_gb"].asNumber() > 0 && h["uptime_s"].asInt() > 0));
        CHECK((h["cpu_percent"].asNumber() >= 0 && h["cpu_percent"].asNumber() <= 100));
        CHECK_EQ(d.svc->engine().db().pendingReportCount(), 0);              // it stays here
        for (int i = 0; i < 5; ++i) d.health();
        CHECK_EQ(looked.load(), 1);
    }

    void whatIsOffAnswersOff()
    {
        Desk d;
        d.start();
        for (const char *m : {"portalPackage", "portalInstall", "portalRequest", "softwareIcon"}) CHECK_MESSAGE(d.c->callSync(m, {{"id", "x"}}).failed(), m);
        CHECK(!d.c->callSync("portal").result["enabled"].asBool());
        CHECK(d.c->callSync("selfService").result["health"].asBool());
        d.cfg.selfService.health = d.cfg.selfService.programs = false;
        d.cfg.portal.enabled = true;
        d.start();
        CHECK(!d.c->callSync("selfService").result["health"].asBool());
        CHECK_EQ(d.c->callSync("health").error, "off");
        CHECK_EQ(d.c->callSync("services").error, "off");
        CHECK_EQ(d.c->callSync("restartService", {{"name", "cups"}}).error, "not-listed");
        d.cfg.portal.enabled = false;
        d.c.reset();
        d.svc = std::make_unique<TestService>(d.cfg);
        std::string why;
        REQUIRE_MESSAGE(d.svc->start(&why), why);
        CHECK(!d.svc->portalEndpoint());                                     // nothing to offer: no socket
    }

    void whatTheFleetSaysIsKept()
    {
        Desk d;
        d.cfg.report.url = "http://127.0.0.1:9/v1/report";
        d.start();
        SelfService *self = d.svc->engine().selfService();
        const auto say = [&](const char *json) { self->advised(Json().set("advice", *Json::parse(json))); };
        say(R"([{"title":"Disk","text":"Empty the bin."}])");
        CHECK_EQ(d.health()["advice"]["items"][0]["text"].asString(), "Empty the bin.");
        for (const char *bad : {R"([{"title":"Disk","text":"a\nb"}])", R"([{"title":""}])", R"("x")"}) say(bad);
        self->advised(Json::Object{});                                        // an answer without it changes nothing
        d.start();                                                           // and through a restart
        CHECK_EQ(d.health()["advice"]["items"].size(), 1);
        CHECK(d.health()["advice"]["at"].isString());
        d.svc->engine().selfService()->advised(Json().set("advice", Json::Array{}));
        CHECK_EQ(d.health()["advice"]["items"].size(), 0);
        d.svc->engine().selfService()->advised(Json().set("advice", *Json::parse(R"([{"title":"Disk","text":""}])")));
        d.cfg.report.url.clear();
        d.start();
        CHECK(d.health()["advice"].isNull());                                // it left the fleet
    }

    void onlyListedServicesAreRestarted()
    {
        Services s;
        Desk d;
        d.machine = s.make();
        d.cfg.selfService.services = {"cups", "gone"};
        d.start();
        CHECK(d.c->callSync("selfService").result["services"].asBool());
        Json seen;
        CHECK(Wait::waitFor([&] { seen = d.c->callSync("services").result; return seen["known"].asBool(); }, 10000));
        REQUIRE_EQ(seen["services"].size(), 2);                               // not ssh: nobody listed it
        CHECK((seen["services"][0]["title"].asString() == "Printing" && seen["services"][0]["state"].asString() == "running" && seen["services"][1]["state"].asString() == "missing"));
        for (const char *no : {"ssh", "", "cups --now", "Cups"}) CHECK_EQ(d.c->callSync("restartService", {{"name", no}}).error, "not-listed");
        CHECK(!d.c->callSync("restartService", {{"name", "cups"}}).failed());
        const auto result = [&] { return d.c->callSync("services").result["services"][0]; };
        CHECK(Wait::waitFor([&] { const Json one = result(); return one.contains("result") && !one["doing"].asBool(); }, 10000));
        CHECK_EQ(result()["result"].asString(), "");
        CHECK_EQ(d.c->callSync("restartService", {{"name", "cups"}}).error, "wait");
        CHECK(d.c->heard("servicesChanged"));
        CHECK_EQ(s.told.size(), 1);
        CHECK_EQ(s.told[0], "Restart cups");
        CHECK(updraft::base::Text::contains(d.svc->engine().history(100).dump(), "at this computer restarted the service cups"));
    }

    void theServicesMustHaveNames()
    {
        std::string why;
        const auto config = [&](const char *services) { return AgentConfig::fromJson(std::string(R"({"policy_repo":"a/b","root_certificate":")" UPDRAFT_TEST_ROOT R"(","self_service":{"services":)") + services + "}}", &why); };
        CHECK_MESSAGE(config(R"(["cups","com.example.print daemon"])"), why);
        for (const char *bad : {R"(["--now"])", R"([""])", R"(["a\nb"])", R"([5])"}) CHECK_MESSAGE((!config(bad) && updraft::base::Text::contains(why, "self_service.services")), std::string(bad), why);
    }

    static HelpKeeper::Host keeper(std::string &saved, std::vector<HelpRequest> &sent, updraft::base::TimePoint &now)
    {
        HelpKeeper::Host h;
        h.saved = [&] { return saved; };
        h.save = [&](const std::string &s) { saved = s; };
        h.changed = [] {};
        h.send = [&](const HelpRequest &r) { sent.push_back(r); };
        h.problems = [] { return std::vector<HelpRequest::Problem>{HelpRequest::problemLine("2026-12-25T10:00:00Z", "Acme: no room")}; };
        h.record = [](const std::string &) {};
        h.now = [&] { return now; };
        return h;
    }
    static ipc::Peer peer(const std::string &user) { ipc::Peer p; p.known = !user.empty(); p.user = user; return p; }

    void askingForHelpThroughTheSocket()
    {
        Desk d;
        d.cfg.report.url = "http://127.0.0.1:9/v1/report";
        d.start();
        CHECK(!d.c->callSync("selfService").result["help"].asBool());         // an administrator switches it on
        CHECK_EQ(d.c->callSync("askForHelp", {{"subject", "slow"}}).error, "off");
        d.cfg.selfService.help = true;
        d.start();
        CHECK(d.c->callSync("selfService").result["help"].asBool());
        const int before = d.svc->engine().db().pendingReportCount();
        CHECK_EQ(d.c->callSync("askForHelp", {{"subject", "nonsense"}}).error, "subject");
        CHECK_EQ(d.c->callSync("askForHelp", {{"subject", "other"}, {"note", "  "}}).error, "note-missing");
        CHECK_EQ(d.c->callSync("askForHelp", {{"subject", "slow"}, {"note", std::string(1001, 'x')}}).error, "note");
        CHECK_EQ(d.c->callSync("askForHelp", {{"subject", "slow"}, {"token", "made up"}}).error, "problems-gone");
        CHECK_EQ(d.svc->engine().db().pendingReportCount(), before);
        const auto asked = d.c->callSync("askForHelp", {{"subject", "slow"}, {"note", "Since Monday"}});
        CHECK_MESSAGE(!asked.failed(), asked.error);
        CHECK_EQ(d.svc->engine().db().pendingReportCount(), before + 1);
        const Json seen = d.c->callSync("help").result;
        CHECK((seen["requests"].size() == 1 && seen["requests"][0]["state"].asString() == "waiting" && seen["left"].asInt() == 4));
        CHECK(Wait::waitFor([&] { return d.c->heard("helpChanged"); }, 5000));
        CHECK(!updraft::base::Text::contains(d.svc->engine().history(100).dump(), "Since Monday"));
        d.start();
        CHECK_EQ(d.c->callSync("help").result["requests"].size(), 1);          // through a restart
        d.cfg.report.url.clear();                                              // and nobody to ask
        d.start();
        CHECK(!d.c->callSync("selfService").result["help"].asBool());
    }

    void onlyOnesOwnRequestsAndFiveADay()
    {
        std::string saved;
        std::vector<HelpRequest> sent;
        auto now = *updraft::base::Time::parseIso("2026-12-25T12:00:00Z");
        auto k = std::make_unique<HelpKeeper>(keeper(saved, sent, now));
        const auto call = [&](const char *m, Json p, const char *who) { return *k->handle(m, p, peer(who)); };
        const auto ask = [&](const char *who, const char *token = "") { return call("askForHelp", Json().set("subject", "slow").set("note", "n").set("token", token), who).error; };
        CHECK(!k->handle("health", {}, peer("501")));
        const std::string token = call("helpProblems", {}, "501").result["token"].asString();
        CHECK_EQ(ask("501", token.c_str()), "");
        REQUIRE_EQ(sent.back().problems.size(), 1);
        CHECK_EQ(ask("501"), "");
        CHECK(sent.back().problems.empty());                                   // nothing that was not ticked
        CHECK_EQ(ask("502"), "");
        const auto count = [&](const char *who) { return call("help", {}, who).result["requests"].size(); };
        CHECK((count("501") == 2 && count("502") == 1 && count("503") == 0 && count("") == 0));
        CHECK((ask("501").empty() && ask("503").empty()));
        CHECK_EQ(ask("502"), "too-many");                                      // of the computer, whoever asks
        CHECK_EQ(sent.size(), 5);
        now += std::chrono::hours(25);
        CHECK_EQ(call("help", {}, "501").result["left"].asInt(), 5);

        k->answered(Json().set("help", Json::Array{HelpState{sent[0].id, HelpState::State::Taken, "2026-12-26T13:00:00Z"}.toJson()}));
        CHECK_EQ(k->seen(), HelpState::seen(Json(Json::Array{HelpState{sent[0].id, HelpState::State::Taken, "2026-12-26T13:00:00Z"}.toJson()})));
        k->answered(Json().set("help", "nonsense"));                           // changes nothing
        k = std::make_unique<HelpKeeper>(keeper(saved, sent, now));
        const Json mine = call("help", {}, "501").result["requests"];
        CHECK((mine[2]["state"].asString() == "taken" && mine[0]["state"].asString() == "waiting"));
        k->forget();
        CHECK((saved.empty() && count("501") == 0));
    }

    void whereNobodyIsNamedAllAreSeen()
    {
        std::string saved;
        std::vector<HelpRequest> sent;
        auto now = *updraft::base::Time::parseIso("2026-12-25T12:00:00Z");
        HelpKeeper k(keeper(saved, sent, now));
        CHECK_EQ(k.handle("askForHelp", Json().set("subject", "network").set("note", ""), peer(""))->error, "");
        const Json all = k.handle("help", {}, peer(""))->result;
        CHECK((all["shared"].asBool() && all["requests"].size() == 1));
        CHECK_EQ(k.handle("help", {}, peer("501"))->result["requests"].size(), 1);
    }
};

UPDRAFT_CASE(TstSelfService, healthIsFoundOutWhenAsked)
UPDRAFT_CASE(TstSelfService, whatIsOffAnswersOff)
UPDRAFT_CASE(TstSelfService, whatTheFleetSaysIsKept)
UPDRAFT_CASE(TstSelfService, onlyListedServicesAreRestarted)
UPDRAFT_CASE(TstSelfService, theServicesMustHaveNames)
UPDRAFT_CASE(TstSelfService, askingForHelpThroughTheSocket)
UPDRAFT_CASE(TstSelfService, onlyOnesOwnRequestsAndFiveADay)
UPDRAFT_CASE(TstSelfService, whereNobodyIsNamedAllAreSeen)
