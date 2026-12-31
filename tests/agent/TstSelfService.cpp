// What whoever sits at a machine sees and does there for themselves (SelfService), through the socket ordinary users
// reach.
#include "Desk.h"
#include "FakeComputer.h"
#include "Services.h"
#include "support/RootText.h"
#include "TestService.h"
#include "updraft/agent/HelpKeeper.h"
#include "updraft/agent/PortalEndpoint.h"
#include "updraft/agent/SelfService.h"
#include "updraft/agent_config/AgentConfig.h"
#include "updraft/model/HelpState.h"

#include <atomic>
#ifdef _WIN32
#include <windows.h>
#else
#include <sys/socket.h>
#endif
#ifdef _WIN32
#include <sddl.h>
#endif

using updraft::base::Json;
using updraft::test::Wait;
using updraft::HelpRequest;
using updraft::HelpState;

class TstSelfService
{
public:
    void healthIsFoundOutWhenAsked()
    {
        Desk desk;
        desk.cfg.report.disks = false;
        std::atomic<int> looked = 0;

        const auto disks = [&](const auto&)
        {
            ++looked;
            return Desk::twoDisks();
        };

        desk.start(disks);
        CHECK_EQ(looked.load(), 0);

        const Json first = desk.health();

        CHECK((first["looking"].asBool() && !first.contains("disks"))); // answered at once

        const Json known = desk.known();

        CHECK(desk.c->heard("healthChanged"));
        CHECK_EQ(known["disks"]["disks"][0]["health"].asString(), "failing");
        CHECK_EQ(known["disks"]["volumes"][0]["used_gb"].asNumber(), 95.0);
        CHECK((known["memory"]["total_gb"].asNumber() > 0 && known["uptime_s"].asInt() > 0));
        CHECK((known["cpu_percent"].asNumber() >= 0 && known["cpu_percent"].asNumber() <= 100));
        CHECK_EQ(desk.svc->engine().db().pendingReportCount(), 0); // it stays here

        for (int i = 0; i < 5; ++i)
        {
            desk.health();
        }

        CHECK_EQ(looked.load(), 1);
    }

    void whatIsOffAnswersOff()
    {
        Desk desk;

        desk.start();

        for (const char* m : { "portalPackage", "portalInstall", "portalRequest", "softwareIcon" })
        {
            CHECK_MESSAGE(desk.c->callSync(m, { { "id", "x" } }).failed(), m);
        }

        CHECK(!desk.c->callSync("portal").result["enabled"].asBool());
        CHECK(desk.c->callSync("selfService").result["health"].asBool());
        desk.cfg.selfService.health = desk.cfg.selfService.programs = false;
        desk.cfg.portal.enabled = true;
        desk.start();
        CHECK(!desk.c->callSync("selfService").result["health"].asBool());
        CHECK_EQ(desk.c->callSync("health").error, "off");
        CHECK_EQ(desk.c->callSync("services").error, "off");
        CHECK_EQ(desk.c->callSync("restartService", { { "name", "cups" } }).error, "not-listed");
        desk.cfg.portal.enabled = false;
        desk.c.reset();
        desk.svc = std::make_unique<TestService>(desk.cfg);

        std::string why;

        REQUIRE_MESSAGE(desk.svc->start(&why), why);
        CHECK(!desk.svc->portalEndpoint()); // nothing to offer: no socket
    }

    void whatTheFleetSaysIsKept()
    {
        Desk desk;
        desk.cfg.report.url = "http://127.0.0.1:9/v1/report";

        desk.start();

        SelfService* self = desk.svc->engine().selfService();

        const auto say = [&](const char* json)
        {
            self->advised(Json().set("advice", *Json::parse(json)));
        };

        say(R"([{"title":"Disk","text":"Empty the bin."}])");
        CHECK_EQ(desk.health()["advice"]["items"][0]["text"].asString(), "Empty the bin.");

        for (const char* bad : { R"([{"title":"Disk","text":"a\nb"}])", R"([{"title":""}])", R"("x")" })
        {
            say(bad);
        }

        self->advised(Json::Object{}); // an answer without it changes nothing
        desk.start();                  // and through a restart
        CHECK_EQ(desk.health()["advice"]["items"].size(), 1);
        CHECK(desk.health()["advice"]["at"].isString());
        desk.svc->engine().selfService()->advised(Json().set("advice", Json::Array{}));
        CHECK_EQ(desk.health()["advice"]["items"].size(), 0);
        desk.svc->engine().selfService()->advised(
            Json().set("advice", *Json::parse(R"([{"title":"Disk","text":""}])")));
        desk.cfg.report.url.clear();
        desk.start();
        CHECK(desk.health()["advice"].isNull()); // it left the fleet
    }

    void onlyListedServicesAreRestarted()
    {
        Services services;
        Desk desk;
        desk.machine = services.make();
        desk.cfg.selfService.services = { "cups", "gone" };

        desk.start();
        CHECK(desk.c->callSync("selfService").result["services"].asBool());

        Json seen;

        const auto done = [&]
        {
            seen = desk.c->callSync("services").result;
            return seen["known"].asBool();
        };

        CHECK(Wait::waitFor(done, 10000));
        REQUIRE_EQ(seen["services"].size(), 2); // not ssh: nobody listed it
        CHECK((seen["services"][0]["title"].asString() == "Printing" &&
               seen["services"][0]["state"].asString() == "running" &&
               seen["services"][1]["state"].asString() == "missing"));

        for (const char* no : { "ssh", "", "cups --now", "Cups" })
        {
            CHECK_EQ(desk.c->callSync("restartService", { { "name", no } }).error, "not-listed");
        }

        CHECK(!desk.c->callSync("restartService", { { "name", "cups" } }).failed());

        const auto result = [&]
        {
            return desk.c->callSync("services").result["services"][0];
        };

        const auto hasFinished = [&]
        {
            const Json one = result();

            return one.contains("result") && !one["doing"].asBool();
        };

        CHECK(Wait::waitFor(hasFinished, 10000));
        CHECK_EQ(result()["result"].asString(), "");
        CHECK_EQ(desk.c->callSync("restartService", { { "name", "cups" } }).error, "wait");
        CHECK(desk.c->heard("servicesChanged"));
        CHECK_EQ(services.told.size(), 1);
        CHECK_EQ(services.told[0], "Restart cups");
        CHECK(updraft::base::Text::contains(desk.svc->engine().history(100).dump(),
                                            "at this computer restarted the service cups"));
    }

    void theServicesMustHaveNames()
    {
        std::string why;

        const auto config = [&](const char* services)
        {
            return AgentConfig::fromJson(std::string(R"({"policy_repo":"a/b","root_certificate":")" UPDRAFT_TEST_ROOT
                                                     R"(","self_service":{"services":)") +
                                             services + "}}",
                                         &why);
        };

        CHECK_MESSAGE(config(R"(["cups","com.example.print daemon"])"), why);

        for (const char* bad : { R"(["--now"])", R"([""])", R"(["a\nb"])", R"([5])" })
        {
            CHECK_MESSAGE((!config(bad) && updraft::base::Text::contains(why, "self_service.services")),
                          std::string(bad), why);
        }
    }

    static HelpKeeper::Host keeper(std::string& saved, std::vector<HelpRequest>& sent, updraft::base::TimePoint& now)
    {
        HelpKeeper::Host host;

        host.saved = [&]
        {
            return saved;
        };

        host.save = [&](const std::string& s)
        {
            saved = s;
        };

        host.changed = [] {};

        host.send = [&](const HelpRequest& r)
        {
            sent.push_back(r);
        };

        host.problems = []
        {
            return std::vector<HelpRequest::Problem>
            {
                HelpRequest::problemLine("2026-12-25T10:00:00Z",
                                         "Acme: no room")
            };
        };

        host.record = [](const std::string&) {};

        host.now = [&]
        {
            return now;
        };

        return host;
    }

    static ipc::Peer peer(const std::string& user)
    {
        ipc::Peer currentPeer;
        currentPeer.known = !user.empty();
        currentPeer.user = user;

        return currentPeer;
    }

    void askingForHelpThroughTheSocket()
    {
        Desk desk;
        desk.cfg.report.url = "http://127.0.0.1:9/v1/report";

        desk.start();
        CHECK(!desk.c->callSync("selfService").result["help"].asBool()); // an administrator switches it on
        CHECK_EQ(desk.c->callSync("askForHelp", { { "subject", "slow" } }).error, "off");
        desk.cfg.selfService.help = true;
        desk.start();
        CHECK(desk.c->callSync("selfService").result["help"].asBool());

        const int before = desk.svc->engine().db().pendingReportCount();

        CHECK_EQ(desk.c->callSync("askForHelp", { { "subject", "nonsense" } }).error, "subject");
        CHECK_EQ(desk.c->callSync("askForHelp", { { "subject", "other" }, { "note", "  " } }).error, "note-missing");
        CHECK_EQ(desk.c->callSync("askForHelp", { { "subject", "slow" }, { "note", std::string(1001, 'x') } }).error,
                 "note");
        CHECK_EQ(desk.c->callSync("askForHelp", { { "subject", "slow" }, { "token", "made up" } }).error,
                 "problems-gone");
        CHECK_EQ(desk.svc->engine().db().pendingReportCount(), before);

        const auto asked = desk.c->callSync("askForHelp", { { "subject", "slow" }, { "note", "Since Monday" } });

        CHECK_MESSAGE(!asked.failed(), asked.error);
        CHECK_EQ(desk.svc->engine().db().pendingReportCount(), before + 1);

        const Json seen = desk.c->callSync("help").result;

        CHECK((seen["requests"].size() == 1 && seen["requests"][0]["state"].asString() == "waiting" &&
               seen["left"].asInt() == 4));

        const auto done = [&]
        {
            return desk.c->heard("helpChanged");
        };

        CHECK(Wait::waitFor(done, 5000));
        CHECK(!updraft::base::Text::contains(desk.svc->engine().history(100).dump(), "Since Monday"));
        desk.start();
        CHECK_EQ(desk.c->callSync("help").result["requests"].size(), 1); // through a restart
        desk.cfg.report.url.clear();                                     // and nobody to ask
        desk.start();
        CHECK(!desk.c->callSync("selfService").result["help"].asBool());
    }

    void onlyOnesOwnRequestsAndFiveADay()
    {
        std::string saved;
        std::vector<HelpRequest> sent;
        auto now = *updraft::base::Time::parseIso("2026-12-25T12:00:00Z");
        auto currentKeeper = std::make_unique<HelpKeeper>(keeper(saved, sent, now));

        const auto call = [&](const char* m, Json p, const char* who)
        {
            return *currentKeeper->handle(m, p, peer(who));
        };

        const auto ask = [&](const char* who, const char* token = "")
        {
            return call("askForHelp", Json().set("subject", "slow").set("note", "n").set("token", token), who).error;
        };

        CHECK(!currentKeeper->handle("health", {}, peer("501")));

        const std::string token = call("helpProblems", {}, "501").result["token"].asString();

        CHECK_EQ(ask("501", token.c_str()), "");
        REQUIRE_EQ(sent.back().problems.size(), 1);
        CHECK_EQ(ask("501"), "");
        CHECK(sent.back().problems.empty()); // nothing that was not ticked
        CHECK_EQ(ask("502"), "");

        const auto count = [&](const char* who)
        {
            return call("help", {}, who).result["requests"].size();
        };

        CHECK((count("501") == 2 && count("502") == 1 && count("503") == 0 && count("") == 0));
        CHECK((ask("501").empty() && ask("503").empty()));
        CHECK_EQ(ask("502"), "too-many"); // of the computer, whoever asks
        CHECK_EQ(sent.size(), 5);
        now += std::chrono::hours(25);
        CHECK_EQ(call("help", {}, "501").result["left"].asInt(), 5);

        currentKeeper->answered(Json().set(
            "help", Json::Array{ HelpState{ sent[0].id, HelpState::State::Taken, "2026-12-26T13:00:00Z" }.toJson() }));
        CHECK_EQ(currentKeeper->seen(),
                 HelpState::seen(Json(Json::Array
                 {
                     HelpState{ sent[0].id, HelpState::State::Taken, "2026-12-26T13:00:00Z" }.toJson()
                 })));
        currentKeeper->answered(Json().set("help", "nonsense")); // changes nothing
        currentKeeper = std::make_unique<HelpKeeper>(keeper(saved, sent, now));

        const Json mine = call("help", {}, "501").result["requests"];

        CHECK((mine[2]["state"].asString() == "taken" && mine[0]["state"].asString() == "waiting"));
        currentKeeper->forget();
        CHECK((saved.empty() && count("501") == 0));
    }

    void whereNobodyIsNamedAllAreSeen()
    {
        std::string saved;
        std::vector<HelpRequest> sent;
        auto now = *updraft::base::Time::parseIso("2026-12-25T12:00:00Z");
        HelpKeeper helpKeeper(keeper(saved, sent, now));

        CHECK_EQ(helpKeeper.handle("askForHelp", Json().set("subject", "network").set("note", ""), peer(""))->error,
                 "");

        const Json all = helpKeeper.handle("help", {}, peer(""))->result;

        CHECK((all["shared"].asBool() && all["requests"].size() == 1));
        CHECK_EQ(helpKeeper.handle("help", {}, peer("501"))->result["requests"].size(), 1);
    }

#ifdef _WIN32
    static std::string me()
    {
        ipc::Peer peer;
        HANDLE token = nullptr;

        alignas(TOKEN_USER) char user[256];

        DWORD size = 0;
        LPSTR sid = nullptr;

        if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token))
        {
            return {};
        }

        peer.known = GetTokenInformation(token, TokenUser, user, sizeof user, &size) &&
                     ConvertSidToStringSidA(reinterpret_cast<TOKEN_USER*>(user)->User.Sid, &sid);
        CloseHandle(token);

        if (sid)
        {
            peer.user = sid;
        }

        LocalFree(sid);
        return ipc::Peer::localAccount(peer);
    }
#else
    static std::string me()
    {
        ipc::Peer peer;
        peer.known = true;
        peer.uid = std::int64_t(::geteuid());

        return ipc::Peer::localAccount(peer);
    }
#endif

    // Allowed beforehand: at once, for no longer than allowed, with a reason; and it ends although everything was
    // switched off meanwhile.
    void administratorForATimeThroughTheSocket()
    {
        const std::string self = me();

        REQUIRE(!self.empty());

        FakeComputer pc;

        pc.put(self, FakeComputer::Is::Yes, FakeComputer::Is::No);

        Desk desk;
        desk.computer = &pc;

        desk.start();
        CHECK(!desk.c->callSync("selfService").result["rights"].asBool());

        for (const char* m : { "rights", "becomeAdmin", "endRights", "askForRights" })
        {
            CHECK_EQ(desk.c->callSync(m).error, "off");
        }

        desk.cfg.selfService.admin =
        {
            {
                self,
                60
            }
        };

        desk.start();
        CHECK(!desk.c->callSync("selfService").result["rights"].asBool()); // accounts.enabled is the other half
        desk.cfg.accountsEnabled = true;
        desk.cfg.report.url = "http://127.0.0.1:9/v1/report";
        desk.start();

        const auto rights = [&]
        {
            return desk.c->callSync("rights").result;
        };

        const auto done = [&]
        {
            return rights()["known"].asBool();
        };

        CHECK(Wait::waitFor(done, 10000));
        CHECK((rights()["account"].asString() == self && rights()["may"].asInt() == 60 && !rights()["ask"].asBool() &&
               !rights()["admin"].asBool()));

        const auto become = [&](std::int64_t minutes, const char* why)
        {
            return desk.c->callSync("becomeAdmin", { { "minutes", minutes }, { "reason", why }, { "account", "anna" } })
                .error;
        };

        CHECK_EQ(become(61, "a printer"), "too-long");
        CHECK_EQ(become(0, "a printer"), "too-long"); // for good is no answer to a limit
        CHECK_EQ(become(30, "  "), "reason");
        CHECK_EQ(desk.c->callSync("askForRights", { { "minutes", 60 }, { "reason", "x" } }).error, "off");
        CHECK(pc.did.empty());
        CHECK_EQ(become(30, "a printer"), "");

        const auto isAdmin = [&]
        {
            return rights()["state"].asString() == "running" && rights()["admin"].asBool();
        };

        CHECK(Wait::waitFor(isAdmin, 10000));
        CHECK((pc.admin(self) == FakeComputer::Is::Yes &&
               pc.admin("anna") == FakeComputer::Is::No)); // whom the window names doesn't matter
        CHECK((rights()["left_s"].asInt() > 1700 && rights()["left_s"].asInt() <= 1800 &&
               desk.c->heard("rightsChanged")));
        CHECK(updraft::base::Text::contains(desk.svc->engine().history(100).dump(), "a printer"));

        bool sent = false;

        for (const auto& [id, body] : desk.svc->engine().db().pendingReports(50))
        {
            sent = sent || (updraft::base::Text::contains(body, "admin_terms") &&
                            updraft::base::Text::contains(body, "\"ahead\""));
        }

        CHECK(sent);

        desk.cfg.accountsEnabled = false; // all of it off, and nobody to tell
        desk.cfg.selfService.admin.clear();
        desk.cfg.report.url.clear();
        desk.start();
        CHECK((desk.c->callSync("selfService").result["rights"].asBool() && rights()["state"].asString() == "running" &&
               rights()["may"].asInt() == 0));
        CHECK_EQ(desk.c->callSync("endRights").error, "");

        const auto isNoAdmin = [&]
        {
            return pc.admin(self) == FakeComputer::Is::No;
        };

        CHECK(Wait::waitFor(isNoAdmin, 10000));

        const auto hasNoRights = [&]
        {
            return !desk.c->callSync("selfService").result["rights"].asBool();
        };

        CHECK(Wait::waitFor(hasNoRights, 10000));
        CHECK_EQ(desk.c->callSync("endRights").error, "off");
    }

    void askingForRightsNamesTheAccount()
    {
        const std::string self = me();
        FakeComputer pc;

        pc.put(self, FakeComputer::Is::Yes, FakeComputer::Is::No);

        Desk desk;
        desk.computer = &pc;
        desk.cfg.accountsEnabled = desk.cfg.selfService.help = true;
        desk.cfg.report.url = "http://127.0.0.1:9/v1/report";

        desk.start();

        const auto done = [&]
        {
            return desk.c->callSync("rights").result["known"].asBool();
        };

        CHECK(Wait::waitFor(done, 10000));
        CHECK(desk.c->callSync("rights").result["ask"].asBool());
        CHECK_EQ(desk.c->callSync("becomeAdmin", { { "minutes", 15 }, { "reason", "x" } }).error, "not-listed");
        CHECK_EQ(desk.c->callSync("askForHelp", { { "subject", "rights" }, { "note", "x" } }).error,
                 "rights"); // not past the agent's word

        const auto ask = [&](std::int64_t minutes, const char* why)
        {
            return desk.c->callSync("askForRights", { { "minutes", minutes }, { "reason", why } }).error;
        };

        CHECK_EQ(ask(60, " "), "note-missing");
        CHECK_EQ(ask(5, "x"), "rights");
        CHECK_EQ(ask(8 * 24 * 60, "x"), "rights");
        CHECK_EQ(ask(60, "a new printer"), "");

        const Json one = desk.c->callSync("help").result["requests"][0];

        CHECK((one["rights"]["account"].asString() == self && one["rights"]["minutes"].asInt() == 60));
        CHECK(pc.did.empty());
        pc.put(self, FakeComputer::Is::Yes, FakeComputer::Is::Yes); // who has them needs none
        desk.start();

        const auto isAdmin = [&]
        {
            return desk.c->callSync("rights").result["admin"].asBool();
        };

        CHECK(Wait::waitFor(isAdmin, 10000));
        CHECK_EQ(ask(60, "x"), "unchanged");
    }

    void whoMayBecomeAdministratorIsChecked()
    {
        std::string why;

        const auto config = [&](const char* admin)
        {
            return AgentConfig::fromJson(std::string(R"({"policy_repo":"a/b","root_certificate":")" UPDRAFT_TEST_ROOT
                                                     R"(","self_service":{"admin":)") +
                                             admin + "}}",
                                         &why);
        };

        const auto good = config(R"({"anna":60,"bob":525600})");

        REQUIRE_MESSAGE(good, why);
        CHECK((good->selfService.admin.at("anna") == 60 && good->selfService.any()));

        for (const char* bad :
        {
            R"({"anna":0})", R"({"anna":14})", R"({"anna":"60"})", R"({"anna":60.5})", R"({"":60})", R"({"a\nb":60})",
            R"(["anna"])"
        })
        {
            CHECK_MESSAGE((!config(bad) && updraft::base::Text::contains(why, "self_service.admin")), std::string(bad),
                          why);
        }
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
UPDRAFT_CASE(TstSelfService, administratorForATimeThroughTheSocket)
UPDRAFT_CASE(TstSelfService, askingForRightsNamesTheAccount)
UPDRAFT_CASE(TstSelfService, whoMayBecomeAdministratorIsChecked)
