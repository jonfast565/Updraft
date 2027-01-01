// The agent's Settings page against what the agent really answers: changing, keeping from the fleet, giving back,
// saving and joining.
#include "../support/QuickLook.h"
#include "Bench.h"
#include "SettingsPageAgent.h"
#include "support/RootText.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Result.h"
#include "updraft/base/Text.h"
#include "updraft/model/EnrollCode.h"
#include "updraft/settings/LocalSettings.h"
#include "updraft/settings_ui/SettingName.h"
#include "updraft/ui/TrayController.h"

#include <QSettings>
#include <QTemporaryDir>
#include <QTest>

using namespace updraft;
using base::Fs;
using base::Json;
using test::QuickLook;
using ui::AgentHelper;
using ui::SettingsDesk;

namespace
{

std::string named(const char* what)
{
    return "updraft-settings-" + std::string(what) + std::to_string(QCoreApplication::applicationPid());
}

}

class TstSettingsPage
{
public:
    void everythingHasAPlaceAndAControl()
    {
        const std::string name = named("a");
        Bench bench({ QString::fromStdString(name) });

        UPDRAFT_COMPARE(int(bench.desk()->state()), int(SettingsDesk::Off));
        bench.look("30-settings-off");

        SettingsPageAgent agent(
            name, "user", R"(,"github_token":"very-secret","proxy":"http://kim:hidden-word@proxy.example.org:8080")");

        bench.desk()->start();
        UPDRAFT_TRY(bench.desk()->state() == SettingsDesk::Filled, 5000);
        REQUIRE(bench.desk()->rows()->count() > 100);

        for (const QVariantMap& r : bench.desk()->rows()->rows())
        {
            const std::string path = r["key"].toString().toStdString();

            REQUIRE_MESSAGE((!r["group"].toString().isEmpty() && !r["text"].toString().isEmpty() &&
                             !r["value"].toString().isEmpty()),
                            path);
            REQUIRE_MESSAGE(
                (!r["value"].toString().contains("secret") && !r["value"].toString().contains("hidden-word")), path);
            bench.desk()->choose(r["key"].toString());

            if (!bench.desk()->whyNotChange().isEmpty() || r["control"].toInt() != SettingsDesk::Other)
            {
                continue;
            }

            bench.desk()->change();
            UPDRAFT_COMPARE(bench.desk()->form()->path(), r["key"].toString()); // its sheet knows it
            bench.desk()->form()->close();
        }

        UPDRAFT_COMPARE(bench.row("github_token")["value"].toString(), QString("Set"));
        REQUIRE((bench.row("install_mode")["control"].toInt() == SettingsDesk::Choice &&
                 bench.row("scripts.enabled")["control"].toInt() == SettingsDesk::Flag));
        bench.desk()->choose("state_dir");
        UPDRAFT_COMPARE(bench.desk()->whyNotChange(), QString("Set when Updraft is installed."));
        REQUIRE(QuickLook::item(bench.w(), "joinFleet") == nullptr); // the program here is not updraftd
        bench.desk()->choose("report.telemetry");
        UPDRAFT_COMPARE(bench.desk()->whyNotChange(), QString("Join a fleet first."));
        bench.look("31-settings");
        bench.desk()->setSearch("nothing like it");
        UPDRAFT_COMPARE(int(bench.desk()->state()), int(SettingsDesk::NoMatch));
        bench.desk()->setSearch("");
        bench.desk()->setFilter(SettingsDesk::Kept);
        UPDRAFT_COMPARE(int(bench.desk()->state()), int(SettingsDesk::Empty));
        bench.desk()->setFilter(SettingsDesk::Here);
        REQUIRE(bench.desk()->rows()->count() > 2);
    }

    void changesAreCollectedAndSaved()
    {
        const std::string name = named("b");
        SettingsPageAgent agent(name, "user");
        Bench bench({ QString::fromStdString(name) });

        bench.desk()->start();
        UPDRAFT_TRY(bench.desk()->state() == SettingsDesk::Filled, 5000);
        bench.desk()->setSearch("scripts");
        QuickLook::settle();
        bench.click("switch-scripts.enabled");
        REQUIRE((bench.desk()->waiting() == 1 && bench.row("scripts.enabled")["on"].toBool() &&
                 bench.row("scripts.enabled")["changed"].toBool()));
        bench.click("switch-scripts.enabled");
        UPDRAFT_COMPARE(bench.desk()->waiting(), 1); // “off” set here is not the same as nothing set
        bench.click("settingClear");
        UPDRAFT_COMPARE(bench.desk()->waiting(), 0);
        bench.click("switch-scripts.enabled");
        bench.desk()->setSearch("");
        bench.desk()->pick("install_mode", 1);
        bench.desk()->choose("github_token");
        bench.click("settingChange");
        UPDRAFT_TRY(QuickLook::item(bench.w(), "settingSecret"), 5000);
        bench.look("32-settings-secret");
        bench.desk()->form()->setText("very-secret");
        bench.click("yes");
        UPDRAFT_COMPARE(bench.row("github_token")["value"].toString().contains("secret"), false);
        bench.desk()->choose("self_service.services");
        bench.click("settingChange");
        UPDRAFT_TRY(bench.desk()->form()->names()->rows()->count() == 2, 5000); // this computer's own
        bench.desk()->form()->names()->toggle("cups");
        bench.look("33-settings-services");
        bench.click("yes");
        UPDRAFT_COMPARE(bench.desk()->waiting(), 4);
        bench.look("34-settings-changes");
        REQUIRE(agent.own()["scripts"].isNull());
        bench.click("settingsSave");
        UPDRAFT_TRY(bench.desk()->waiting() == 0 && !bench.desk()->busy(), 5000);
        REQUIRE((agent.own()["scripts"]["enabled"] == Json(true) && agent.own()["install_mode"] == Json("ask") &&
                 agent.own()["github_token"] == Json("very-secret") &&
                 agent.own()["self_service"]["services"][0] == Json("cups")));
        REQUIRE((bench.jobs.size() == 1 && !bench.jobs[0].everybody && bench.jobs[0].verb == "settings-apply"));

        for (const std::string& arg : bench.jobs[0].args)
        {
            REQUIRE(arg.find("very-secret") == std::string::npos);
        }

        agent.load();
        UPDRAFT_TRY((bench.from("scripts.enabled") == "This computer" && bench.row("scripts.enabled")["on"].toBool()),
                    5000);
        agent.undo("install_mode is not known");
        UPDRAFT_TRY(bench.desk()->said().contains("taken back"), 5000);
        bench.look("35-settings-undone");
        bench.desk()->dismiss();
        REQUIRE(bench.desk()->said().isEmpty());
    }

    void howTheSystemsSettingsStand()
    {
        using Is = SystemState::Is;
        const std::string name = named("s");
        SettingsPageAgent agent(
            name, "system",
            R"(,"report":{"url":"https://fleet.example.org/v1/report"},"system":{"apply":"keep","firewall":"on","services":{"web":{"system":"linux","service":"nginx","state":"running"},"mail":{"system":"linux","service":"postfix","state":"off"}}})");
        Bench bench({ QString::fromStdString(name) });

        bench.desk()->start();
        UPDRAFT_TRY(bench.from("system.firewall") == "This computer", 5000);
        agent.system(
        {
            { "firewall", { Is::InPlace, "" } },
            { "service:web", { Is::InPlace, "" } },
            { "service:mail", { Is::Impossible, "no-service" } }
        });
        UPDRAFT_TRY(bench.from("system.services") == "1 of 2 not in place", 5000);
        UPDRAFT_COMPARE(bench.from("system.firewall"), QString("This computer"));
        bench.desk()->choose("system.services");
        REQUIRE((bench.desk()->about().contains("mail: Not possible: there is no such service") &&
                 bench.desk()->about().contains("web: In place")));
        bench.desk()->setSearch("operating system");
        bench.look("40-settings-system");
    }

    void theFleetsValueIsKeptAndGivenBack()
    {
        const std::string name = named("c");
        SettingsPageAgent agent(name, "system", R"(,"report":{"url":"https://fleet.example.org/v1/report"})");

        agent.fleet(R"({"keep_packages":9,"defer_on_metered":false})");

        Bench bench({ QString::fromStdString(name) });

        bench.desk()->start();
        UPDRAFT_TRY(bench.from("keep_packages") == "Fleet", 5000);
        bench.desk()->choose("keep_packages");
        UPDRAFT_COMPARE(bench.desk()->whyNotChange(), QString("Set by the fleet."));
        REQUIRE(!bench.row("defer_on_metered")["able"].toBool());
        bench.look("36-settings-fleet");
        bench.click("settingKeep");
        UPDRAFT_COMPARE(bench.row("keep_packages")["value"].toString(), QString("9")); // nothing jumps
        REQUIRE((bench.desk()->whyNotChange().isEmpty() && bench.desk()->asksFirst()));
        bench.click("settingChange");
        bench.desk()->form()->setText("3");
        bench.click("yes");

        bench.refuse = AgentHelper::Result
        {
            false,
            true,
            -1,
            ""
        };

        bench.click("settingsSave");
        UPDRAFT_TRY(bench.desk()->said().contains("administrator"), 5000);
        REQUIRE((bench.desk()->waiting() == 1 && agent.own()["locks"].isNull())); // a no costs nothing
        bench.refuse.reset();
        bench.click("settingsSave");
        UPDRAFT_TRY(bench.desk()->waiting() == 0 && !bench.desk()->busy(), 5000);
        REQUIRE((agent.own()["locks"][0] == Json("keep_packages") && agent.own()["keep_packages"] == Json(3) &&
                 bench.jobs.back().everybody));
        agent.load();
        UPDRAFT_TRY(bench.from("keep_packages") == "Kept here", 5000);
        bench.desk()->setFilter(SettingsDesk::Kept);
        UPDRAFT_COMPARE(bench.desk()->rows()->count(), 1);
        REQUIRE(bench.desk()->about().contains("The fleet: 9"));
        bench.look("37-settings-kept");
        bench.click("settingGiveBack");
        bench.desk()->setFilter(SettingsDesk::All);
        UPDRAFT_COMPARE(bench.row("keep_packages")["value"].toString(), QString("9"));
        bench.click("settingsSave");
        UPDRAFT_TRY(bench.desk()->waiting() == 0 && !bench.desk()->busy(), 5000);
        REQUIRE(agent.own()["locks"].size() == 0);
    }

    // What only fails together with other settings is said before an administrator is asked for.
    void aBadChangeAsksNobody()
    {
        const std::string name = named("d");
        SettingsPageAgent agent(name, "system");
        Bench bench({ QString::fromStdString(name) });

        bench.desk()->start();
        UPDRAFT_TRY(bench.desk()->state() == SettingsDesk::Filled, 5000);
        bench.desk()->set("wake.send", true);
        bench.click("settingsSave");
        UPDRAFT_TRY(bench.desk()->said().startsWith("Not saved: "), 5000);
        REQUIRE((bench.jobs.empty() && bench.desk()->waiting() == 1));
        bench.click("settingsDiscard");
        UPDRAFT_COMPARE(bench.desk()->waiting(), 0);
    }

    void twoAgentsAreTwoSetsOfSettings()
    {
        const std::string all = named("e");
        const std::string mine = named("f");
        SettingsPageAgent agent(all, "system", R"(,"keep_packages":4)");
        SettingsPageAgent settingsPageAgent(mine, "user", R"(,"keep_packages":6)");
        Bench bench({ QString::fromStdString(all), QString::fromStdString(mine) });

        bench.desk()->start();
        UPDRAFT_TRY((bench.desk()->agents() == QStringList{ "Everybody here", "Only me" } &&
                     bench.desk()->state() == SettingsDesk::Filled),
                    5000);
        UPDRAFT_COMPARE(bench.row("keep_packages")["value"].toString(), QString("4"));
        bench.desk()->set("scripts.enabled", true);
        bench.desk()->setAgent(1);
        UPDRAFT_TRY(bench.row("keep_packages")["value"].toString() == "6", 5000);
        REQUIRE((bench.desk()->waiting() == 0 && !bench.desk()->asksFirst()));
        bench.look("38-settings-two-agents");
        bench.desk()->setAgent(0);
        UPDRAFT_COMPARE(bench.desk()->waiting(), 1); // each has its own
    }

    // Asked once by itself, and later in the settings
    void updraftKeepsItselfUpToDate()
    {
        Bench bench({});
        ui::KeepUpdatedDesk* keep = bench.win.desk()->keepUpdated();
        const std::string token = "github_pat_secret";
        std::vector<AgentHelper::Job> jobs;

        AgentHelper::Result result
        {
            false,
            false,
            1,
            "error: GitHub does not accept this token"
        };

        bool open = false;

        const auto run = [&](const AgentHelper::Job& job)
        {
            jobs.push_back(job);
            return result;
        };

        const auto look = [&](const std::string&, bool)
        {
            return Json().set("why", "").set("open", open);
        };

        const auto settings = [&]
        {
            return std::make_unique<QSettings>(bench.dir.filePath("keep.ini"), QSettings::IniFormat);
        };

        int byItself = 0;

        const auto onAsksNow = [&]
        {
            ++byItself;
        };

        QObject::connect(keep, &ui::KeepUpdatedDesk::asksNow, keep, onAsksNow);
        keep->setProgram("/x/updraftd");
        keep->setRun(run);
        keep->setLook(look);
        keep->start(settings(), 0);
        UPDRAFT_TRY(byItself == 1, 5000);
        UPDRAFT_TRY(QuickLook::item(bench.w(), "keepToken"), 5000);
        REQUIRE(!QuickLook::enabled(bench.w(), "yes"));
        bench.look("36-keep-updated");
        keep->setToken(QString::fromStdString(token));
        bench.click("yes");
        UPDRAFT_TRY(keep->refused() == "GitHub does not accept this token", 5000);
        bench.look("36-keep-updated-refused");
        REQUIRE((jobs.size() == 1 && jobs[0].verb == "keep-updated" && jobs[0].everybody &&
                 Json::parse(jobs[0].text).value_or(Json())["token"].asString() == token));

        for (const std::string& arg : jobs[0].args)
        {
            REQUIRE(!base::Text::contains(arg, token));
        }

        bench.click("no");
        REQUIRE(keep->token().isEmpty());

        open = true; // the repository is public by now
        keep->start(settings(), 0);
        UPDRAFT_TRY(!keep->needsToken(), 5000);
        UPDRAFT_COMPARE(byItself, 1);
        bench.look("36-settings-keep-updated");
        keep->begin();
        QuickLook::settle();
        bench.look("36-keep-updated-public");
        result = { true, false, 0, "" };
        bench.click("yes");
        UPDRAFT_TRY(!keep->offered(), 5000);
        UPDRAFT_COMPARE(jobs.back().text, std::string(R"({"token":""})"));
    }

    void aComputerJoinsAFleet()
    {
        ui::JoinForm form;
        QTemporaryDir dir;
        const std::string code =
            EnrollCode::from(base::Crypto::randomBytes(EnrollCode::kHalf), base::Crypto::generateKeyPair().secretKey)
                ->text();
        const std::string file = dir.filePath("agent.json").toStdString();

        REQUIRE(Fs::writeFileAtomic(
            file, SettingsPageAgent::json(R"({"root_certificate":")" UPDRAFT_TEST_ROOT
                                          R"(","report":{"url":"https://fleet.example.org/v1/report"}})")
                      .set("enroll_code", code)
                      .dump()));

        std::vector<AgentHelper::Job> jobs;

        AgentHelper::Result result
        {
            false,
            false,
            1,
            "the code was used already"
        };

        const auto pick = [&]
        {
            return QString::fromStdString(file);
        };

        form.setPick(pick);

        const auto run = [&](const AgentHelper::Job& j)
        {
            jobs.push_back(j);
            return result;
        };

        form.setRun(run);
        form.about("/x/updraftd", "", true);
        form.begin();
        form.setServer("http://fleet.example.org");
        REQUIRE((!form.serverProblem().isEmpty() && !form.whyNot().isEmpty()));
        form.setServer({});
        form.setCode(QString::fromStdString(code)); // alone: the agent looks for the server
        REQUIRE(form.whyNot().isEmpty());
        form.send();
        UPDRAFT_TRY(form.refused() == "the code was used already", 5000);
        UPDRAFT_COMPARE(SettingsPageAgent::json(jobs.back().text).size(), std::size_t(1));
        jobs.clear();
        form.setServer("https://fleet.example.org"); // half of the other way is none
        REQUIRE(!form.whyNot().isEmpty());
        form.setCode("ABC");
        REQUIRE(!form.codeProblem().isEmpty());
        form.choose();
        REQUIRE((form.server() == "https://fleet.example.org/v1/report" && form.codeProblem().isEmpty() &&
                 form.root().size() == 79));
        UPDRAFT_COMPARE(form.whyNot(), QString("Compare the fingerprint first."));
        form.setCompared(true);
        REQUIRE(form.whyNot().isEmpty());
        form.send();
        UPDRAFT_TRY(form.refused() == "the code was used already", 5000);
        REQUIRE((jobs.size() == 1 && jobs[0].verb == "enroll" && jobs[0].everybody &&
                 SettingsPageAgent::json(jobs[0].text)["code"] == Json(code)));

        for (const std::string& arg : jobs[0].args)
        {
            REQUIRE(arg.find(code) == std::string::npos);
        }

        int joined = 0;

        const auto onJoined = [&]
        {
            ++joined;
        };

        QObject::connect(&form, &ui::JoinForm::joined, &form, onJoined);
        result = { true, false, 0, "" };
        form.send();
        UPDRAFT_TRY(joined == 1, 5000);

        Bench bench({}); // and its sheet

        const auto pickFile = [&]
        {
            return QString::fromStdString(file);
        };

        bench.desk()->join()->setPick(pickFile);
        bench.desk()->join()->about("/x/updraftd", "", true);
        bench.desk()->join()->begin();
        UPDRAFT_TRY(QuickLook::item(bench.w(), "joinRoot"), 5000);
        bench.click("joinRoot");
        REQUIRE(!QuickLook::enabled(bench.w(), "yes"));
        bench.click("joinCompared");
        REQUIRE(QuickLook::enabled(bench.w(), "yes"));
        bench.look("39-join");
    }
};

UPDRAFT_CASE(TstSettingsPage, everythingHasAPlaceAndAControl)
UPDRAFT_CASE(TstSettingsPage, changesAreCollectedAndSaved)
UPDRAFT_CASE(TstSettingsPage, theFleetsValueIsKeptAndGivenBack)
UPDRAFT_CASE(TstSettingsPage, aBadChangeAsksNobody)
UPDRAFT_CASE(TstSettingsPage, twoAgentsAreTwoSetsOfSettings)
UPDRAFT_CASE(TstSettingsPage, updraftKeepsItselfUpToDate)
UPDRAFT_CASE(TstSettingsPage, aComputerJoinsAFleet)
UPDRAFT_CASE(TstSettingsPage, howTheSystemsSettingsStand)
