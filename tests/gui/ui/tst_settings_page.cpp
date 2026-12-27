// The agent's Settings page against what the agent really answers: changing, keeping from the fleet, giving back, saving and joining.
#include "../support/QuickLook.h"
#include "updraft/agent/CentralSettings.h"
#include "updraft/agent/OwnFile.h"
#include "updraft/agent/SettingsEndpoint.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/io/QtReactor.h"
#include "updraft/ipc/Client.h"
#include "updraft/ipc/Server.h"
#include "updraft/model/EnrolCode.h"
#include "updraft/model/MachineSettings.h"
#include "updraft/settings/LocalSettings.h"
#include "updraft/settings_ui/SettingName.h"
#include "updraft/ui/AgentWindow.h"
#include "updraft/ui/TrayController.h"

#include "RootText.h"

#include <QSettings>
#include <QTemporaryDir>
#include <QTest>

#include <mutex>

using namespace updraft;
using agent::AgentConfig;
using agent::CentralSettings;
using agent::SettingsEndpoint;
using base::Fs;
using base::Json;
using settings::LocalSettings;
using test::QuickLook;
using ui::AgentHelper;
using ui::SettingsDesk;

namespace
{

Json json(const std::string& text)
{
    std::string why;
    const auto o = Json::parse(text, &why);
    REQUIRE_MESSAGE(o, why);
    return *o;
}

class Quiet final : public notify::NotificationSink
{
public:
    void show(const notify::Notification&) override {}
};

// One agent's settings socket with a real file behind it; its window's changes go through what updraftd does with them.
class Agent
{
public:
    Agent(const std::string& name, const std::string& scope, const std::string& more = "")
        : m_server(m_reactor,
                   [this](const std::string& m, const Json& p)
                   {
                       return SettingsEndpoint::handle(m_config, m_now, m, p);
                   })
    {
        REQUIRE(m_dir.isValid());
        const std::string dir = m_dir.path().toStdString();
        REQUIRE(Fs::writeFileAtomic(file(),
                                    json(R"({"root_certificate":")" UPDRAFT_TEST_ROOT
                                         R"(","source":{"kind":"https","url":"https://u.example.org/"},"products":[])" +
                                         more + "}")
                                        .set("scope", scope)
                                        .set("state_dir", dir)
                                        .set("ipc_name", dir + "/none")
                                        .dump(2),
                                    Fs::Access::Private));
        load();
        std::string why;
        REQUIRE_MESSAGE(m_server.listen(ipc::Client::settingsName(name), false, &why), why);
    }

    std::string file() const { return (m_dir.path() + "/agent.json").toStdString(); }

    Json own() const { return json(Fs::readFile(file(), 1 << 20).value_or("")); }

    void fleet(const std::string& settings)
    {
        SettingsKeeper k;
        k.offer({ SettingsSchema::Part::Everyday, 1, "m", {}, json(settings) });
        REQUIRE(Fs::writeFileAtomic(m_dir.path().toStdString() + CentralSettings::kFile, k.dump()));
        load();
    }

    void load()
    {
        std::string why;
        auto c = CentralSettings::load(file(), &why, [](const std::string&, const std::string&) {}, false);
        REQUIRE_MESSAGE(c, why);
        m_config = *c;
        m_server.broadcast("settingsChanged", Json(Json::Object{}));
    }

    void system(SystemReport::States states)
    {
        m_now.system = std::move(states);
        m_server.broadcast("settingsChanged", Json(Json::Object{}));
    }

    void undo(const std::string& why)
    {
        m_config.undone = why;
        m_server.broadcast("settingsChanged", Json(Json::Object{}));
    }

private:
    QTemporaryDir m_dir;
    io::QtReactor m_reactor;
    AgentConfig m_config;
    SettingsEndpoint::Now m_now;
    ipc::Server m_server;
};

class Bench
{
public:
    explicit Bench(const QStringList& names)
        : client(names),
          notifier(&sink, &settings),
          win(&client, &notifier)
    {
        desk()->setRun(
            [this](const AgentHelper::Job& job)
            {
                const std::lock_guard l(lock);
                jobs.push_back(job);
                return refuse ? *refuse : apply(job);
            });
        desk()->setLook(
            [](const std::string&)
            {
                return json(
                    R"({"self_service.services":["cups","ssh"],"netboot.interface":["en0","en7"],"self_service.admin":["anna"],"terminal.shell":["/bin/zsh"],"os_packages.manager":["auto","brew"]})");
            });
        win.show();
        win.showPlace(ui::AgentDesk::Settings);
        QuickLook::settle();
    }

    SettingsDesk* desk() { return win.desk()->settings(); }

    QQuickWindow* w() { return win.window(); }

    QVariantMap row(const QString& path)
    {
        for (const QVariantMap& r : desk()->rows()->rows())
        {
            if (r["key"] == path)
            {
                return r;
            }
        }

        return {};
    }

    QString from(const QString& path) { return row(path)["from"].toString(); }

    void click(const QString& name)
    {
        test::Wait::wait(150);
        REQUIRE_MESSAGE(QuickLook::click(w(), name), qPrintable(name));
        QuickLook::settle();
    }

    void look(const QString& name)
    {
        QuickLook::settle();
        UPDRAFT_COMPARE(QuickLook::unnamed(w()), QString());
        QuickLook::snapBoth(w(), name);
    }

    std::optional<AgentHelper::Result> refuse;
    std::vector<AgentHelper::Job> jobs;
    std::mutex lock;
    QTemporaryDir dir;
    QSettings settings{ dir.filePath("s.ini"), QSettings::IniFormat };
    Quiet sink;
    ui::QtAgentClient client;
    notify::Notifier notifier;
    ui::AgentWindow win;

private:
    static AgentHelper::Result apply(AgentHelper::Job job)
    {
        if (!job.everybody)
        {
            job.program = UPDRAFTD_EXE;
            return AgentHelper::run(job);
        } // the real one, as this user

        std::string why;

        const auto edit = settings::SettingsEdit::parse(job.text, &why);
        if (edit)
        {
            why = agent::OwnFile::apply(job.args.at(1), *edit);
        }

        return { why.empty(), false, why.empty() ? 0 : 1, why };
    }
};

std::string named(const char* what)
{
    return "updraft-settings-" + std::string(what) + std::to_string(QCoreApplication::applicationPid());
}

} // namespace

class TstSettingsPage
{
public:
    void everythingHasAPlaceAndAControl()
    {
        const std::string name = named("a");
        Bench b({ QString::fromStdString(name) });
        UPDRAFT_COMPARE(int(b.desk()->state()), int(SettingsDesk::Off));
        b.look("30-settings-off");
        Agent a(name, "user",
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
        Agent a(name, "user");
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
        Agent a(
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
        Agent a(name, "system", R"(,"report":{"url":"https://fleet.example.org/v1/report"})");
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
        Agent a(name, "system");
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
        const std::string all = named("e"), mine = named("f");
        Agent a(all, "system", R"(,"keep_packages":4)"), m(mine, "user", R"(,"keep_packages":6)");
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
        REQUIRE(Fs::writeFileAtomic(file, json(R"({"root_certificate":")" UPDRAFT_TEST_ROOT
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

        form.setPick(
            [&]
            {
                return QString::fromStdString(file);
            });
        form.setRun(
            [&](const AgentHelper::Job& j)
            {
                jobs.push_back(j);
                return result;
            });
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
                 json(jobs[0].text)["code"] == Json(code)));

        for (const std::string& arg : jobs[0].args)
        {
            REQUIRE(arg.find(code) == std::string::npos);
        }

        int joined = 0;
        QObject::connect(&form, &ui::JoinForm::joined, &form,
                         [&]
                         {
                             ++joined;
                         });
        result = { true, false, 0, "" };
        form.send();
        UPDRAFT_TRY(joined == 1, 5000);
        Bench b({}); // and its sheet
        b.desk()->join()->setPick(
            [&]
            {
                return QString::fromStdString(file);
            });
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
