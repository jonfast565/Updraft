// The agent's Settings page against what the agent really answers: changing, keeping from the fleet, giving back,
// saving and joining.
#include "../support/QuickLook.h"
#include "Bench.h"
#include "SettingsPageAgent.h"
#include "support/RootText.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Result.h"
#include "updraft/model/EnrolCode.h"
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
        Bench b({ QString::fromStdString(name) });
        UPDRAFT_COMPARE(int(b.desk()->state()), int(SettingsDesk::Off));
        b.look("30-settings-off");
        SettingsPageAgent a(name, "user",
                            R"(,"github_token":"very-secret","proxy":"http://kim:hidden-word@proxy.example.org:8080")");
        b.desk()->start();
        UPDRAFT_TRY(b.desk()->state() == SettingsDesk::Filled, 5000);
        REQUIRE(b.desk()->rows()->count() > 100);

        for (const QVariantMap& r : b.desk()->rows()->rows())
        {
            const std::string path = r["key"].toString().toStdString();
            REQUIRE_MESSAGE((!r["group"].toString().isEmpty() && !r["text"].toString().isEmpty() &&
                             !r["value"].toString().isEmpty()),
                            path);
            REQUIRE_MESSAGE(
                (!r["value"].toString().contains("secret") && !r["value"].toString().contains("hidden-word")), path);
            b.desk()->choose(r["key"].toString());

            if (!b.desk()->whyNotChange().isEmpty() || r["control"].toInt() != SettingsDesk::Other)
            {
                continue;
            }

            b.desk()->change();
            UPDRAFT_COMPARE(b.desk()->form()->path(), r["key"].toString()); // its sheet knows it
            b.desk()->form()->close();
        }

        UPDRAFT_COMPARE(b.row("github_token")["value"].toString(), QString("Set"));
        REQUIRE((b.row("install_mode")["control"].toInt() == SettingsDesk::Choice &&
                 b.row("scripts.enabled")["control"].toInt() == SettingsDesk::Flag));
        b.desk()->choose("state_dir");
        UPDRAFT_COMPARE(b.desk()->whyNotChange(), QString("Set when Updraft is installed."));
        REQUIRE(QuickLook::item(b.w(), "joinFleet") == nullptr); // the program here is not updraftd
        b.desk()->choose("report.telemetry");
        UPDRAFT_COMPARE(b.desk()->whyNotChange(), QString("Join a fleet first."));
        b.look("31-settings");
        b.desk()->setSearch("nothing like it");
        UPDRAFT_COMPARE(int(b.desk()->state()), int(SettingsDesk::NoMatch));
        b.desk()->setSearch("");
        b.desk()->setFilter(SettingsDesk::Kept);
        UPDRAFT_COMPARE(int(b.desk()->state()), int(SettingsDesk::Empty));
        b.desk()->setFilter(SettingsDesk::Here);
        REQUIRE(b.desk()->rows()->count() > 2);
    }

    void changesAreCollectedAndSaved()
    {
        const std::string name = named("b");
        SettingsPageAgent a(name, "user");
        Bench b({ QString::fromStdString(name) });
        b.desk()->start();
        UPDRAFT_TRY(b.desk()->state() == SettingsDesk::Filled, 5000);
        b.desk()->setSearch("scripts");
        QuickLook::settle();
        b.click("switch-scripts.enabled");
        REQUIRE((b.desk()->waiting() == 1 && b.row("scripts.enabled")["on"].toBool() &&
                 b.row("scripts.enabled")["changed"].toBool()));
        b.click("switch-scripts.enabled");
        UPDRAFT_COMPARE(b.desk()->waiting(), 1); // “off” set here is not the same as nothing set
        b.click("settingClear");
        UPDRAFT_COMPARE(b.desk()->waiting(), 0);
        b.click("switch-scripts.enabled");
        b.desk()->setSearch("");
        b.desk()->pick("install_mode", 1);
        b.desk()->choose("github_token");
        b.click("settingChange");
        UPDRAFT_TRY(QuickLook::item(b.w(), "settingSecret"), 5000);
        b.look("32-settings-secret");
        b.desk()->form()->setText("very-secret");
        b.click("yes");
        UPDRAFT_COMPARE(b.row("github_token")["value"].toString().contains("secret"), false);
        b.desk()->choose("self_service.services");
        b.click("settingChange");
        UPDRAFT_TRY(b.desk()->form()->names()->rows()->count() == 2, 5000); // this computer's own
        b.desk()->form()->names()->toggle("cups");
        b.look("33-settings-services");
        b.click("yes");
        UPDRAFT_COMPARE(b.desk()->waiting(), 4);
        b.look("34-settings-changes");
        REQUIRE(a.own()["scripts"].isNull());
        b.click("settingsSave");
        UPDRAFT_TRY(b.desk()->waiting() == 0 && !b.desk()->busy(), 5000);
        REQUIRE((a.own()["scripts"]["enabled"] == Json(true) && a.own()["install_mode"] == Json("ask") &&
                 a.own()["github_token"] == Json("very-secret") &&
                 a.own()["self_service"]["services"][0] == Json("cups")));
        REQUIRE((b.jobs.size() == 1 && !b.jobs[0].everybody && b.jobs[0].verb == "settings-apply"));

        for (const std::string& arg : b.jobs[0].args)
        {
            REQUIRE(arg.find("very-secret") == std::string::npos);
        }

        a.load();
        UPDRAFT_TRY((b.from("scripts.enabled") == "This computer" && b.row("scripts.enabled")["on"].toBool()), 5000);
        a.undo("install_mode is not known");
        UPDRAFT_TRY(b.desk()->said().contains("taken back"), 5000);
        b.look("35-settings-undone");
        b.desk()->dismiss();
        REQUIRE(b.desk()->said().isEmpty());
    }

    void howTheSystemsSettingsStand()
    {
        using Is = SystemState::Is;
        const std::string name = named("s");
        SettingsPageAgent a(
            name, "system",
            R"(,"report":{"url":"https://fleet.example.org/v1/report"},"system":{"apply":"keep","firewall":"on","services":{"web":{"system":"linux","service":"nginx","state":"running"},"mail":{"system":"linux","service":"postfix","state":"off"}}})");
        Bench b({ QString::fromStdString(name) });
        b.desk()->start();
        UPDRAFT_TRY(b.from("system.firewall") == "This computer", 5000);
        a.system(
        {
            { "firewall", { Is::InPlace, "" } },
            { "service:web", { Is::InPlace, "" } },
            { "service:mail", { Is::Impossible, "no-service" } }
        });
        UPDRAFT_TRY(b.from("system.services") == "1 of 2 not in place", 5000);
        UPDRAFT_COMPARE(b.from("system.firewall"), QString("This computer"));
        b.desk()->choose("system.services");
        REQUIRE((b.desk()->about().contains("mail: Not possible: there is no such service") &&
                 b.desk()->about().contains("web: In place")));
        b.desk()->setSearch("operating system");
        b.look("40-settings-system");
    }

    void theFleetsValueIsKeptAndGivenBack()
    {
        const std::string name = named("c");
        SettingsPageAgent a(name, "system", R"(,"report":{"url":"https://fleet.example.org/v1/report"})");
        a.fleet(R"({"keep_packages":9,"defer_on_metered":false})");
        Bench b({ QString::fromStdString(name) });
        b.desk()->start();
        UPDRAFT_TRY(b.from("keep_packages") == "Fleet", 5000);
        b.desk()->choose("keep_packages");
        UPDRAFT_COMPARE(b.desk()->whyNotChange(), QString("Set by the fleet."));
        REQUIRE(!b.row("defer_on_metered")["able"].toBool());
        b.look("36-settings-fleet");
        b.click("settingKeep");
        UPDRAFT_COMPARE(b.row("keep_packages")["value"].toString(), QString("9")); // nothing jumps
        REQUIRE((b.desk()->whyNotChange().isEmpty() && b.desk()->asksFirst()));
        b.click("settingChange");
        b.desk()->form()->setText("3");
        b.click("yes");

        b.refuse = AgentHelper::Result
        {
            false,
            true,
            -1,
            ""
        };

        b.click("settingsSave");
        UPDRAFT_TRY(b.desk()->said().contains("administrator"), 5000);
        REQUIRE((b.desk()->waiting() == 1 && a.own()["locks"].isNull())); // a no costs nothing
        b.refuse.reset();
        b.click("settingsSave");
        UPDRAFT_TRY(b.desk()->waiting() == 0 && !b.desk()->busy(), 5000);
        REQUIRE((a.own()["locks"][0] == Json("keep_packages") && a.own()["keep_packages"] == Json(3) &&
                 b.jobs.back().everybody));
        a.load();
        UPDRAFT_TRY(b.from("keep_packages") == "Kept here", 5000);
        b.desk()->setFilter(SettingsDesk::Kept);
        UPDRAFT_COMPARE(b.desk()->rows()->count(), 1);
        REQUIRE(b.desk()->about().contains("The fleet: 9"));
        b.look("37-settings-kept");
        b.click("settingGiveBack");
        b.desk()->setFilter(SettingsDesk::All);
        UPDRAFT_COMPARE(b.row("keep_packages")["value"].toString(), QString("9"));
        b.click("settingsSave");
        UPDRAFT_TRY(b.desk()->waiting() == 0 && !b.desk()->busy(), 5000);
        REQUIRE(a.own()["locks"].size() == 0);
    }

    // What only fails together with other settings is said before an administrator is asked for.
    void aBadChangeAsksNobody()
    {
        const std::string name = named("d");
        SettingsPageAgent a(name, "system");
        Bench b({ QString::fromStdString(name) });
        b.desk()->start();
        UPDRAFT_TRY(b.desk()->state() == SettingsDesk::Filled, 5000);
        b.desk()->set("wake.send", true);
        b.click("settingsSave");
        UPDRAFT_TRY(b.desk()->said().startsWith("Not saved: "), 5000);
        REQUIRE((b.jobs.empty() && b.desk()->waiting() == 1));
        b.click("settingsDiscard");
        UPDRAFT_COMPARE(b.desk()->waiting(), 0);
    }

    void twoAgentsAreTwoSetsOfSettings()
    {
        const std::string all = named("e");
        const std::string mine = named("f");
        SettingsPageAgent a(all, "system", R"(,"keep_packages":4)");
        SettingsPageAgent m(mine, "user", R"(,"keep_packages":6)");
        Bench b({ QString::fromStdString(all), QString::fromStdString(mine) });
        b.desk()->start();
        UPDRAFT_TRY((b.desk()->agents() == QStringList{ "Everybody here", "Only me" } &&
                     b.desk()->state() == SettingsDesk::Filled),
                    5000);
        UPDRAFT_COMPARE(b.row("keep_packages")["value"].toString(), QString("4"));
        b.desk()->set("scripts.enabled", true);
        b.desk()->setAgent(1);
        UPDRAFT_TRY(b.row("keep_packages")["value"].toString() == "6", 5000);
        REQUIRE((b.desk()->waiting() == 0 && !b.desk()->asksFirst()));
        b.look("38-settings-two-agents");
        b.desk()->setAgent(0);
        UPDRAFT_COMPARE(b.desk()->waiting(), 1); // each has its own
    }

    void aComputerJoinsAFleet()
    {
        ui::JoinForm form;
        QTemporaryDir dir;
        const std::string code =
            EnrolCode::from(base::Crypto::randomBytes(EnrolCode::kHalf), base::Crypto::generateKeyPair().secretKey)
                ->text();
        const std::string file = dir.filePath("agent.json").toStdString();
        REQUIRE(Fs::writeFileAtomic(
            file, SettingsPageAgent::json(R"({"root_certificate":")" UPDRAFT_TEST_ROOT
                                          R"(","report":{"url":"https://fleet.example.org/v1/report"}})")
                      .set("enrol_code", code)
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
        REQUIRE((jobs.size() == 1 && jobs[0].verb == "enrol" && jobs[0].everybody &&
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
        Bench b({}); // and its sheet
        const auto pickFile = [&]
        {
            return QString::fromStdString(file);
        };

        b.desk()->join()->setPick(pickFile);
        b.desk()->join()->about("/x/updraftd", "", true);
        b.desk()->join()->begin();
        UPDRAFT_TRY(QuickLook::item(b.w(), "joinRoot"), 5000);
        b.click("joinRoot");
        REQUIRE(!QuickLook::enabled(b.w(), "yes"));
        b.click("joinCompared");
        REQUIRE(QuickLook::enabled(b.w(), "yes"));
        b.look("39-join");
    }
};

UPDRAFT_CASE(TstSettingsPage, everythingHasAPlaceAndAControl)
UPDRAFT_CASE(TstSettingsPage, changesAreCollectedAndSaved)
UPDRAFT_CASE(TstSettingsPage, theFleetsValueIsKeptAndGivenBack)
UPDRAFT_CASE(TstSettingsPage, aBadChangeAsksNobody)
UPDRAFT_CASE(TstSettingsPage, twoAgentsAreTwoSetsOfSettings)
UPDRAFT_CASE(TstSettingsPage, aComputerJoinsAFleet)
UPDRAFT_CASE(TstSettingsPage, howTheSystemsSettingsStand)
