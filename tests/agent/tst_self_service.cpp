// What whoever sits at a machine sees and does there for themselves (SelfService), through the socket ordinary users reach.
#include "AgentFixture.h"
#include "IpcPeers.h"
#include "updraft/agent/PortalEndpoint.h"
#include "updraft/agent/SelfService.h"

#include <atomic>

using updraft::base::Json;
using updraft::test::Wait;

namespace {

struct Desk {
    Fixture f;
    AgentConfig cfg;
    std::unique_ptr<TestService> svc;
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
        svc = std::make_unique<TestService>(cfg);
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
        d.cfg.selfService.health = false;
        d.cfg.portal.enabled = true;
        d.start();
        CHECK(!d.c->callSync("selfService").result["health"].asBool());
        CHECK_EQ(d.c->callSync("health").error, "off");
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
};

UPDRAFT_CASE(TstSelfService, healthIsFoundOutWhenAsked)
UPDRAFT_CASE(TstSelfService, whatIsOffAnswersOff)
UPDRAFT_CASE(TstSelfService, whatTheFleetSaysIsKept)
