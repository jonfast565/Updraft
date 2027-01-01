// "Joining" and "Settings" on the Machines page of the Qt Quick console, against a real in-process fleet server that
// signs. UPDRAFT_SCREENSHOTS=<dir> saves them in light and dark mode. No picture is taken while a code is shown.
#include "../support/QtTestUtil.h"
#include "../support/QuickLook.h"
#include "JoiningQuickBench.h"
#include "support/RootText.h"
#include "support/ThisComputer.h"
#include "updraft/agent_config/AgentConfig.h"
#include "updraft/console_core/ConsoleCore.h"
#include "updraft/console_core/JoinDesk.h"
#include "updraft/fleet_forms/FleetSorting.h"
#include "updraft/keys/KeyRing.h"
#include "updraft/legacy/Config.h"
#include "updraft/settings/SettingShape.h"
#include "updraft/settings_ui/SettingName.h"

#include <QClipboard>
#include <QGuiApplication>
#include <QTemporaryDir>

using namespace updraft;
using namespace updraft::fleet_ui;
using settings::SettingShape;
using settings_ui::SettingName;
using accounts::Role;
using base::Json;
using keys::KeyRing;
using test::QuickLook;

class TstJoiningQuick
{
public:
    void machinesJoinAndAreVouchedFor()
    {
        JoiningQuickBench bench;

        bench.two();
        bench.click("machineViews"); // its middle one
        UPDRAFT_COMPARE(bench.desk()->machinesView(), int(ConsoleDesk::JoiningMachines));
        UPDRAFT_COMPARE(bench.joining()->waiting(), 2);
        UPDRAFT_COMPARE(bench.standing(JoiningQuickBench::kLobby), QString("Joined with your code"));
        bench.look("joining");

        // All with one click, but their names are shown first. "Cancel" changes nothing.
        bench.click("vouchAll");
        UPDRAFT_TRY(bench.shown("namesSheet") || bench.shown("names"), 5000);

        QStringList names;

        for (const auto& r : bench.joining()->names()->rows()->rows())
        {
            names << r.value("text").toString();
        }

        REQUIRE((names.contains("“Lobby”") && names.contains("“Hall”") && bench.joining()->names()->count() == 2));
        bench.look("joining-names");
        bench.click("no");
        UPDRAFT_COMPARE(bench.standing(JoiningQuickBench::kLobby), QString("Joined with your code"));

        // A name the server swaps while it is being read is not signed.
        bench.joining()->vouchAll();
        bench.report(JoiningQuickBench::kLobby, "Vault");
        bench.reload();
        UPDRAFT_TRY(bench.nameOf(JoiningQuickBench::kLobby) == "Vault", 10000);
        bench.joining()->vouchTicked();
        UPDRAFT_COMPARE(bench.standing(JoiningQuickBench::kLobby), QString("Joined with your code"));
        bench.report(JoiningQuickBench::kLobby, "Lobby");
        bench.reload();
        UPDRAFT_TRY(bench.nameOf(JoiningQuickBench::kLobby) == "Lobby", 10000);
        bench.click("vouchAll");
        bench.click("yes");
        UPDRAFT_TRY(bench.standing(JoiningQuickBench::kLobby) == "Vouched for by Sam" &&
                        bench.standing(JoiningQuickBench::kHall) == "Vouched for by Sam",
                    10000);
        UPDRAFT_TRY(!bench.shown("vouchAll") && bench.joining()->waiting() == 0, 5000);

        // Shut out, let in, and joining again: asked first, "Cancel" has the keyboard.
        bench.choose(JoiningQuickBench::kHall);
        REQUIRE(!bench.shown("vouch"));
        bench.click("shut");
        UPDRAFT_TRY_COMPARE(bench.focus(), QString("no"), 5000);
        bench.look("joining-shut");
        bench.key(Qt::Key_Return);
        UPDRAFT_COMPARE(bench.standing(JoiningQuickBench::kHall), QString("Vouched for by Sam"));
        bench.click("shut");
        bench.click("yes");
        UPDRAFT_TRY(bench.standing(JoiningQuickBench::kHall) == "Shut out", 10000);
        UPDRAFT_COMPARE(bench.text("shut"), QString("Let in"));
        bench.click("shut");
        UPDRAFT_TRY(bench.standing(JoiningQuickBench::kHall) == "Vouched for by Sam", 10000);
        bench.click("again");
        bench.click("yes");
        UPDRAFT_TRY(bench.standing(JoiningQuickBench::kHall) == "May join again", 10000);
    }

    // Under another name than the one vouched for: the server could have swapped two of them.
    void aChangedNameIsAskedAbout()
    {
        JoiningQuickBench bench;

        bench.two();
        bench.core.joinDesk()->vouch(
            { JoiningQuickBench::q(JoiningQuickBench::kLobby), JoiningQuickBench::q(JoiningQuickBench::kHall) });
        UPDRAFT_TRY(bench.joining()->waiting() == 0 && bench.standing(JoiningQuickBench::kHall) == "Vouched for by Sam",
                    10000);
        bench.report(JoiningQuickBench::kLobby, "Hall");
        bench.report(JoiningQuickBench::kHall, "Lobby");
        bench.reload();
        bench.desk()->setMachinesView(ConsoleDesk::JoiningMachines);
        UPDRAFT_TRY(bench.standing(JoiningQuickBench::kLobby) == "Vouched for as “Lobby”" &&
                        bench.standing(JoiningQuickBench::kHall) == "Vouched for as “Hall”",
                    10000);
        UPDRAFT_COMPARE(bench.joining()->waiting(), 2);
        UPDRAFT_COMPARE(bench.joining()->fitting(), 0);
        bench.choose(JoiningQuickBench::kLobby);
        UPDRAFT_COMPARE(bench.joining()->tone(), int(ui_style::Tone::Warning));
        UPDRAFT_TRY(!bench.shown("vouchAll") && bench.text("vouch") == "Vouch…", 5000);
        bench.look("joining-renamed");
        bench.click("vouch");
        UPDRAFT_COMPARE(bench.joining()->names()->rows()->rows()[0].value("text").toString(),
                        QString("“Hall”, until now “Lobby”"));
        bench.look("joining-renamed-asked");
        bench.click("no");
        UPDRAFT_COMPARE(bench.standing(JoiningQuickBench::kLobby), QString("Vouched for as “Lobby”"));

        // Several at once: none is ticked, and only what is ticked is signed.
        bench.click("vouchNames");
        REQUIRE((bench.joining()->names()->rows()->count() == 2 && bench.joining()->names()->count() == 0 &&
                 !bench.on("yes")));
        bench.joining()->vouchTicked();
        UPDRAFT_COMPARE(bench.joining()->waiting(), 2);
        bench.joining()->names()->toggle(JoiningQuickBench::q(JoiningQuickBench::kLobby));
        bench.click("yes");
        UPDRAFT_TRY(bench.standing(JoiningQuickBench::kLobby) == "Vouched for by Sam", 10000);
        UPDRAFT_COMPARE(bench.standing(JoiningQuickBench::kHall), QString("Vouched for as “Hall”"));
        UPDRAFT_COMPARE(bench.joining()->waiting(), 1);
    }

    void aStrangersMachineIsComparedFirst()
    {
        JoiningQuickBench bench;

        bench.stranger(JoiningQuickBench::kLobby);
        bench.core.joinDesk()->load();
        bench.desk()->setMachinesView(ConsoleDesk::JoiningMachines);
        UPDRAFT_TRY(bench.standing(JoiningQuickBench::kLobby) == "Not vouched for", 10000);
        REQUIRE(!bench.shown("vouchAll"));
        bench.choose(JoiningQuickBench::kLobby);

        const QString print =
            JoiningQuickBench::q(KeyFingerprint::of(bench.machines.at(JoiningQuickBench::kLobby).publicKey));

        UPDRAFT_COMPARE(bench.text("fingerprint"), print);
        UPDRAFT_COMPARE(bench.text("vouch"), QString("Vouch…"));
        bench.click("vouch");
        UPDRAFT_TRY_COMPARE(bench.focus(), QString("givenPrint"), 5000);
        UPDRAFT_COMPARE(bench.text("askedPrint"), print);
        REQUIRE(!bench.on("yes"));
        bench.type("givenPrint", "not it");
        REQUIRE((!bench.on("yes") && !bench.joining()->givenProblem().isEmpty()));
        bench.type("givenPrint", print.left(63)); // almost is not enough
        REQUIRE(!bench.on("yes"));
        bench.type("givenPrint", QString(64, '0'));
        REQUIRE((!bench.on("yes") && bench.joining()->givenProblem().contains("not the fingerprint")));
        bench.joining()->vouchAsked(); // also not past the button
        UPDRAFT_COMPARE(bench.standing(JoiningQuickBench::kLobby), QString("Not vouched for"));
        bench.look("joining-compare");
        bench.type("givenPrint", print);
        bench.key(Qt::Key_Return);

        if (bench.shown("givenPrint"))
        {
            bench.click("yes");
        }

        UPDRAFT_TRY(bench.standing(JoiningQuickBench::kLobby) == "Vouched for by Sam", 10000);
    }

    // The open half goes to the server, the secret one is shown once.
    // What this computer lacks is said before anything is filled in, with the way to it.
    void aCodeNeedsAKeyFirst()
    {
        JoiningQuickBench bench;

        KeyRing::use(std::make_unique<KeyRing>(std::make_shared<secret_store::MemoryStore>(), std::string()));
        bench.desk()->addMachine();
        UPDRAFT_TRY(bench.shown("codeMissing"), 5000);
        REQUIRE((bench.text("codeMissing").contains("approval key") && !bench.on("yes")));
        bench.look("new-code-no-key");
        bench.click("codeFix");
        UPDRAFT_COMPARE(bench.desk()->place(), int(ConsoleDesk::Keys));
        UPDRAFT_COMPARE(bench.desk()->keys()->chosen(), QString("mine"));
        test::ThisComputer::forget();
        bench.desk()->addMachine();
        UPDRAFT_TRY(bench.text("codeMissing").contains("root certificate"), 5000);
    }

    // Old systems go by the server's key: where the trust file says nothing of it, the form says so, and leads to it.
    void anUnknownServerIsSaidWhereACodeIsMade()
    {
        for (const bool admitted : { true, false })
        {
            JoiningQuickBench bench("olaf", accounts::Role::Admin, admitted);

            bench.desk()->setMachinesView(ConsoleDesk::JoiningMachines);
            UPDRAFT_TRY(bench.core.joinDesk()->oldPort() > 0, 10000);
            bench.click("newCode");
            UPDRAFT_TRY_COMPARE(bench.focus(), QString("codeName"), 5000);
            REQUIRE(!bench.shown("codeServer"));
            bench.click("codeOld");
            UPDRAFT_TRY(bench.shown("codeServer") == !admitted, 5000);

            if (admitted)
            {
                continue;
            }

            REQUIRE(bench.text("codeServer").contains("certificate"));
            bench.look("new-code-unknown-server");
            UPDRAFT_COMPARE(QuickLook::unnamed(bench.w()), QString());
            bench.click("codeGrant");
            UPDRAFT_TRY(bench.desk()->place() == ConsoleDesk::Keys && !bench.shown("codeServer"), 5000);
            UPDRAFT_TRY(bench.desk()->keys()->chosen().startsWith("ask:"), 5000);
            bench.look("new-code-grant");
        }
    }

    void aCodeComesWithItsSettingsFile()
    {
        JoiningQuickBench bench;

        bench.desk()->setMachinesView(ConsoleDesk::JoiningMachines);
        UPDRAFT_TRY(bench.core.joinDesk()->oldPort() > 0, 10000);

        QStringList notices;

        const auto onNotice = [&](const QString& text)
        {
            notices << text;
        };

        QObject::connect(&bench.core, &ConsoleCore::notice, &bench.client, onNotice);

        for (const bool old : { false, true })
        {
            bench.click("newCode");
            UPDRAFT_TRY_COMPARE(bench.focus(), QString("codeName"), 5000);
            bench.type("codeDays", "0");
            REQUIRE((!bench.on("yes") && !bench.joining()->form()->daysProblem().isEmpty()));
            bench.type("codeDays", "3");

            if (old)
            {
                bench.click("codeOld");
            }

            REQUIRE(bench.on("codeUses") == !old);
            bench.look(old ? "new-code-old" : "new-code");
            bench.click("yes");
            UPDRAFT_TRY(bench.shown("copyCode"), 10000);

            const QString code = bench.text("code");
            const QString file = bench.files.filePath(old ? "config.jsn" : "agent.json");

            REQUIRE((!code.isEmpty() && bench.text("command").contains(code) == !old));
            UPDRAFT_COMPARE(QuickLook::unnamed(bench.w()), QString());
            bench.click("copyCode");
            UPDRAFT_COMPARE(QGuiApplication::clipboard()->text(), code);
            QGuiApplication::clipboard()->clear();

            const auto ask = [&](const QString& suggestion)
            {
                REQUIRE(file.endsWith(suggestion));
                return file;
            };

            bench.joining()->form()->setAskFile(ask);
            bench.click("saveCode");

            const std::string text = base::Fs::readFile(file.toStdString(), 1 << 20).value();

#ifndef _WIN32 // there it is an access list, which Qt does not show (tst_base_fstime)
            UPDRAFT_COMPARE(int(QFile::permissions(file) &
                                (QFile::ReadGroup | QFile::ReadOther | QFile::WriteGroup | QFile::WriteOther)),
                            0);
#endif

            std::string why;
            if (old)
            {
                const auto config = legacy::Config::fromJson(text, legacy::Paths(legacy::Paths::Style::Windows), &why);

                REQUIRE_MESSAGE(config, why);
                REQUIRE((config->report.commands && config->report.identify));
                REQUIRE((config->enrollCode == code.toStdString() &&
                         config->report.server->text() ==
                             "http://127.0.0.1:" + std::to_string(bench.s->server().oldClientsPort())));
            }
            else
            {
                const Json parsed = *Json::parse(text);

                UPDRAFT_COMPARE(parsed["report"]["url"].asString(), bench.s->base() + "/v1/report");
                UPDRAFT_COMPARE(parsed["enroll_code"].asString(), code.toStdString());
                REQUIRE((parsed["report"]["commands"].asBool() && parsed["report"]["live"].asBool() &&
                         parsed["report"]["identify"].asBool()));
            }

            bench.click("codeDone");
            UPDRAFT_TRY(!bench.shown("codeDone"), 5000);
            UPDRAFT_COMPARE(bench.joining()->form()->code(), QString()); // forgotten

            const std::string listed = bench.s->call("GET", "/admin/enrollment", bench.admin).text;

            REQUIRE(listed.find(code.toStdString()) == std::string::npos);

            for (const QString& n : notices)
            {
                REQUIRE(!n.contains(code));
            }
        }

        UPDRAFT_TRY(bench.core.joinDesk()->codes().size() == 2, 10000);
        bench.look("joining-codes");
        bench.click("removeCode");
        bench.click("yes");
        UPDRAFT_TRY(bench.joining()->list()->count() == 1, 10000);
    }

    void settingsInLayers()
    {
        JoiningQuickBench bench;

        bench.two();
        bench.desk()->setMachinesView(ConsoleDesk::SettingsOfMachines);
        UPDRAFT_TRY(bench.shown("settings"), 10000);
        bench.settings()->choose("check_interval_minutes");
        bench.click("changeSetting");
        UPDRAFT_TRY_COMPARE(bench.focus(), QString("settingText"), 5000);
        bench.type("settingText", "2");
        REQUIRE((!bench.on("yes") && !bench.settings()->form()->problem().isEmpty()));
        bench.look("setting-number");
        bench.type("settingText", "30");
        bench.click("yes");
        UPDRAFT_TRY(bench.setting("check_interval_minutes", "value") == "30" && !bench.shown("settingText"), 10000);

        const auto flag = [](int option)
        {
            return [option](SettingForm* f)
            {
                f->setOption(option);
            };
        };

        bench.settings()->open({ "group", "kiosks" });
        bench.change("terminal.enabled", flag(1));
        bench.settings()->open({ "group", "lab" });
        bench.change("terminal.enabled", flag(0));
        REQUIRE((bench.on("groupUp") && !bench.on("groupDown")));
        bench.click("groupUp");
        UPDRAFT_TRY(bench.on("groupDown") && !bench.on("groupUp"), 10000);

        // The machine takes them with its next report, and says what it did. From its details there is a way to its
        // settings.
        const Json got = bench.report(JoiningQuickBench::kLobby, "Lobby")["settings"];

        REQUIRE(got.size() == 1);

        const Json file = *Json::parse(got[0]["file"].asString());

        bench.report(JoiningQuickBench::kLobby, "Lobby",
                     Json()
                         .set("everyday", file["serial"])
                         .set("protected", 0)
                         .set("locks", Json(Json::Array{ "terminal" }))
                         .set("ignored", Json(Json::Array{ "check_interval_minutes" })));
        bench.desk()->openMachine(JoiningQuickBench::q(JoiningQuickBench::kLobby));
        UPDRAFT_COMPARE(bench.desk()->machinesView(), int(ConsoleDesk::AllMachines));
        bench.click("more");
        UPDRAFT_TRY(bench.shown("menuSettings"), 5000);
        bench.click("menuSettings");
        UPDRAFT_COMPARE(bench.settings()->place(), "machine:" + JoiningQuickBench::q(JoiningQuickBench::kLobby));
        UPDRAFT_TRY(bench.text("settingsStanding") == "In force", 10000);
        UPDRAFT_COMPARE(bench.setting("terminal.enabled", "note"), QString("Locked there"));
        UPDRAFT_COMPARE(bench.setting("check_interval_minutes", "note"), QString("Not possible there"));
        bench.settings()->open({ "machine", JoiningQuickBench::q(JoiningQuickBench::kHall) });
        UPDRAFT_TRY(bench.setting("check_interval_minutes", "from") == "All machines", 10000);
        UPDRAFT_COMPARE(bench.setting("check_interval_minutes", "value"), QString("30"));
        UPDRAFT_COMPARE(bench.setting("terminal.enabled", "value"), QString("Off"));
        UPDRAFT_COMPARE(bench.setting("terminal.enabled", "from"), QString("Group kiosks"));
        bench.change("terminal.enabled", flag(0));
        UPDRAFT_COMPARE(bench.setting("terminal.enabled", "from"), QString("This machine"));
        bench.look("machine-settings");

        const int all = bench.settings()->settings()->count();

        bench.click("onlySet");
        REQUIRE((bench.settings()->settings()->count() < all &&
                 bench.settings()->settings()->rowOf("terminal.enabled") >= 0));
        bench.look("machine-settings-only-set");
        bench.click("onlySet");
        bench.type("settingSearch", "remote desktop");
        REQUIRE((bench.settings()->settings()->rowOf("terminal.enabled") < 0 &&
                 bench.settings()->settings()->rowOf("desktop.ask") >= 0));
        bench.type("settingSearch", "");
        bench.settings()->choose("terminal.enabled");
        bench.click("clearSetting");
        bench.click("yes");
        UPDRAFT_TRY(bench.setting("terminal.enabled", "from") == "Group kiosks", 10000);
        UPDRAFT_TRY_COMPARE(bench.text("whyNotChange"), QString("It is not set here."), 5000);

        // Several machines at once: what is the same on all, and a change for each of them.
        const auto hall = JoiningQuickBench::q(JoiningQuickBench::kHall);
        const auto lobby = JoiningQuickBench::q(JoiningQuickBench::kLobby);

        bench.change("terminal.enabled", flag(0));
        bench.settings()->open(FleetSettings::placeOf({ hall, lobby }));
        UPDRAFT_COMPARE(bench.settings()->name(), QString("2 machines"));
        UPDRAFT_COMPARE(bench.setting("terminal.enabled", "from"), QString("Not the same on all"));
        bench.look("machine-settings-several");
        bench.change("terminal.enabled", flag(0));
        UPDRAFT_TRY(bench.setting("terminal.enabled", "from") == "2 machines", 10000);
        UPDRAFT_COMPARE(bench.setting("terminal.enabled", "value"), QString("On"));

        for (const QString& id : { hall, lobby })
        {
            REQUIRE(!SettingsSchema::at(bench.settings()->source()->settingsOf({ "machine", id }), "terminal.enabled")
                         .isNull());
        }

        bench.settings()->choose("terminal.enabled");
        bench.click("clearSetting");
        bench.click("yes");
        UPDRAFT_TRY(SettingsSchema::at(bench.settings()->source()->settingsOf({ "machine", lobby }), "terminal.enabled")
                        .isNull(),
                    10000);
        bench.settings()->open({ "machine", hall });

        // A category counts more than all machines, and less than a group.
        const auto sorted = bench.s->call(
            "PUT", "/admin/machine-categories", bench.admin,
            Json()
                .set("categories",
                     *Json::parse(R"([{"id":"site","name":"Site","values":[{"id":"berlin","name":"Berlin"}]}])"))
                .set("revision", bench.s->call("GET", "/admin/machine-categories", bench.admin).body["revision"]));

        REQUIRE_MESSAGE(sorted.status == 200, sorted.text);
        REQUIRE(bench
                    .post("/admin/machine-categories/values",
                          Json()
                              .set("machines", Json(Json::Array{ Json(JoiningQuickBench::kHall) }))
                              .set("set", Json().set("site", "berlin")))
                    .status == 200);
        bench.core.sorting()->load();
        UPDRAFT_TRY(bench.core.sorting()->isValue("site.berlin"), 10000);
        bench.click("addPlace");
        bench.settings()->setOfferKind(MachineSettingsDesk::Categories);
        UPDRAFT_TRY(bench.shown("offer-category:site.berlin"), 5000);
        bench.look("settings-for");
        bench.click("offer-category:site.berlin");
        UPDRAFT_COMPARE(bench.settings()->name(), QString("Site: Berlin"));

        const auto fill = [](SettingForm* f)
        {
            f->setText("45");
        };

        bench.change("check_interval_minutes", fill);
        REQUIRE(!bench.shown("groupUp")); // they go in the order of the categories
        bench.settings()->choose("host_groups");
        REQUIRE(!bench.settings()->whyNotChange().isEmpty());
        bench.settings()->open({ "machine", JoiningQuickBench::q(JoiningQuickBench::kHall) });
        UPDRAFT_TRY(bench.setting("check_interval_minutes", "from") == "Site: Berlin", 10000);
    }

    // What the machines say about the settings of their operating system, for all of them and for one.
    void howTheSystemsSettingsStand()
    {
        JoiningQuickBench bench;

        bench.two();
        bench.desk()->setMachinesView(ConsoleDesk::SettingsOfMachines);
        UPDRAFT_TRY(bench.shown("settings"), 10000);

        const auto fill = [](SettingForm* f)
        {
            f->setOption(0);
        };

        bench.change("system.firewall", fill);
        UPDRAFT_COMPARE(bench.setting("system.firewall", "value"), QString("On"));
        UPDRAFT_COMPARE(bench.setting("system.firewall", "note"), QString("“These settings” is off"));

        const auto chooseOption = [](SettingForm* f)
        {
            f->setOption(2);
        };

        bench.change("system.apply", chooseOption);

        const auto system = [&](const std::string& id, const char* states)
        {
            bench.report(
                id, id == JoiningQuickBench::kLobby ? "Lobby" : "Hall", Json(Json::Object{}),
                Json()
                    .set("type", "system")
                    .set("machine", id)
                    .set("report",
                         Json().set("at", id).set("states", *Json::parse(states)).set("events", Json(Json::Array{}))));
        };

        system(JoiningQuickBench::kLobby, R"({"firewall":{"state":"in-place"}})");
        system(JoiningQuickBench::kHall, R"j({"firewall":{"state":"failed","why":"no-rule: sshd (22/tcp)"}})j");
        bench.settings()->retry();
        UPDRAFT_TRY(bench.setting("system.firewall", "note") == "Not in place on 1 of 2", 10000);
        bench.settings()->choose("system.firewall");
        UPDRAFT_TRY_COMPARE(bench.text("stand-firewall"), QString("In place on 1, could not be set on 1"), 5000);
        UPDRAFT_COMPARE(bench.text("stand-" + JoiningQuickBench::q(JoiningQuickBench::kHall)),
                        QString("Could not be set: it would cut off sshd (22/tcp)"));
        bench.type("settingSearch", "operating system");
        QTest::mouseMove(bench.w(), { 5, 5 }); // off the rows, whose tip would be in the pictures
        bench.look("settings-system");
        bench.click("standsAt-" + JoiningQuickBench::q(JoiningQuickBench::kHall));
        UPDRAFT_COMPARE(bench.settings()->place(), "machine:" + JoiningQuickBench::q(JoiningQuickBench::kHall));
        UPDRAFT_TRY(bench.setting("system.firewall", "note") == "Could not be set", 10000);
        bench.settings()->open({ "group", "kiosks" });
        UPDRAFT_COMPARE(bench.setting("system.firewall", "note"), QString("Not in place on 1 of 2"));
        bench.settings()->open({ "group", "lab" });
        UPDRAFT_COMPARE(bench.setting("system.firewall", "note"), QString());
        bench.settings()->open({ "group", "kiosks" });

        const auto form = [&](const QString& path, const std::vector<std::pair<QString, QString>>& parts)
        {
            bench.settings()->choose(path);
            bench.settings()->change();
            UPDRAFT_TRY(bench.shown("yes"), 5000);
            bench.settings()->form()->add();

            for (const auto& [key, text] : parts)
            {
                bench.settings()->form()->setPart(key, text);
            }

            QuickLook::settle();
            bench.look("setting-" + path);
            bench.settings()->form()->close();
            UPDRAFT_TRY(!bench.shown("yes"), 5000);
        };

        form("system.files",
        {
            { "name", "motd" },
            { "path", "/etc/motd" },
            { "text", "Welcome.\nThis computer belongs to the library." }
        });
        form("system.services", { { "name", "web" }, { "service", "nginx" } });
        form("system.registry", { { "name", "lock" } });
        bench.desk()->openMachine(JoiningQuickBench::q(JoiningQuickBench::kHall));
        UPDRAFT_TRY(bench.shown("system-firewall"), 10000);
        bench.look("machine-system");
    }

    // What could run code waits until a person has read and signed it.
    void aPersonApprovesWhatCouldRunCode()
    {
        JoiningQuickBench bench;

        bench.two();
        bench.desk()->setMachinesView(ConsoleDesk::SettingsOfMachines);
        UPDRAFT_TRY(bench.shown("settings"), 10000);
        bench.settings()->choose("terminal.shell");
        bench.click("changeSetting");
        REQUIRE(bench.settings()->form()->byPerson());
        bench.type("settingText", "zsh");
        REQUIRE(!bench.on("yes")); // the agent takes a whole path only
        bench.type("settingText", "/bin/zsh");
        bench.click("yes");
        UPDRAFT_TRY(bench.shown("approveSettings"), 10000);
        UPDRAFT_COMPARE(bench.text("approveSettings"), QString("Approve for 2 machines…"));
        bench.click("approveSettings");
        UPDRAFT_TRY(bench.shown("toApprove"), 10000);
        UPDRAFT_COMPARE(bench.settings()->approving()->count(), 1);

        const QVariantMap row = bench.settings()->approving()->rows()[0];

        REQUIRE((row["value"] == "/bin/zsh" && row["line"].toString().startsWith("2 machines: ")));
        bench.look("sign-settings");
        bench.click("no");
        UPDRAFT_COMPARE(bench.settings()->waiting(), 2);
        bench.click("approveSettings");
        UPDRAFT_TRY(bench.shown("toApprove"), 10000);
        bench.click("yes");
        UPDRAFT_TRY(!bench.shown("approveSettings"), 10000);

        const Json approvedOnes = bench.report(JoiningQuickBench::kHall, "Hall")["settings"];

        const auto matches = [](const Json& o)
        {
            return base::Text::contains(o["file"].asString(), "/bin/zsh");
        };

        REQUIRE(std::any_of(approvedOnes.array().begin(), approvedOnes.array().end(), matches));
    }

    // Nothing in a value may hide from the person who signs it.
    void whatIsApprovedIsReadInFull()
    {
        FleetSettings::Waiting all(1);
        all[0].file.part = SettingsSchema::Part::Protected;
        all[0].file.settings =
            Json()
                .set("terminal", Json().set("shell", "/bin/sh\u202e -c evil"))
                .set("collect", Json().set("entries", Json().set("logs", Json(Json::Array{ "/var/log/a", "/etc/x" }))));
        all[0].file.machine = "0123456789abcdef";

        const auto fields = [](const std::string&)
        {
            return std::string("Hall");
        };

        const auto rows = MachineSettingsDesk::describe(all, fields);

        UPDRAFT_COMPARE(rows.front()["line"].toString(),
                        QString("1 machine: Hall (01234567)")); // which one: the name is the server's word

        QStringList text;

        for (const auto& r : rows)
        {
            text << r["value"].toString();
        }

        const QString said = text.join(u'\n');

        REQUIRE_MESSAGE((said.contains("⟨U+202E⟩") && said.contains("/var/log/a") && said.contains("/etc/x") &&
                         !said.contains(QChar(0x202e))),
                        qPrintable(said));
    }

    // The keyboard alone, and the smallest window.
    void withKeysAndInASmallWindow()
    {
        JoiningQuickBench bench;

        bench.two();
        bench.w()->resize(bench.w()->minimumSize());
        test::Wait::wait(100);
        bench.desk()->setMachinesView(ConsoleDesk::JoiningMachines);
        bench.look("joining-small");
        REQUIRE(bench.reach("joining"));

        const QString first = bench.joining()->chosen();

        bench.key(Qt::Key_Down);
        REQUIRE(bench.joining()->chosen() != first);
        REQUIRE(bench.reach("vouch"));

        const std::string id = bench.joining()->chosen().section(u':', 1).toStdString();

        bench.key(Qt::Key_Space);
        UPDRAFT_TRY(bench.standing(id) == "Vouched for by Sam", 10000);
        bench.desk()->setMachinesView(ConsoleDesk::SettingsOfMachines);
        UPDRAFT_TRY(bench.shown("settings"), 10000);
        bench.look("settings-small");
        REQUIRE(bench.reach("settings"));
        bench.settings()->choose("maintenance_window");
        bench.key(Qt::Key_Return);
        UPDRAFT_TRY(bench.shown("part-start"), 5000);
        REQUIRE(bench.reach("part-start"));
        bench.type("part-start", "25:00");
        REQUIRE((bench.focus() == "part-start" && !bench.on("yes"))); // typing keeps the field
        bench.type("part-start", "22:00");
        bench.type("part-end", "05:00");
        bench.click("day-mon");
        bench.look("setting-parts-small");
        bench.click("yes");
        UPDRAFT_TRY(bench.setting("maintenance_window", "value") == "Mon, 22:00 to 05:00", 10000);
        bench.settings()->choose("products");
        bench.settings()->change();
        UPDRAFT_TRY(bench.shown("addEntry"), 5000);
        bench.click("addEntry");
        bench.look("setting-products-small");
        bench.key(Qt::Key_Escape);
        UPDRAFT_TRY(!bench.shown("addEntry"), 5000);
    }

    void aViewerIsToldWhy()
    {
        JoiningQuickBench bench("vera", Role::Viewer);

        bench.desk()->setMachinesView(ConsoleDesk::JoiningMachines);
        UPDRAFT_COMPARE(bench.joining()->state(), int(JoiningDesk::NotAllowed));
        REQUIRE((!bench.on("newCode") && !bench.joining()->words().isEmpty()));
        bench.look("joining-viewer");
        bench.desk()->setMachinesView(ConsoleDesk::SettingsOfMachines);
        UPDRAFT_COMPARE(bench.settings()->state(), int(MachineSettingsDesk::NotAllowed));
        bench.look("settings-viewer");
    }

    void everySettingHasANameAndAFieldThatFits()
    {
        SettingForm form;

        for (const auto& e : SettingsSchema::entries())
        {
            if (e.part == SettingsSchema::Part::Software)
            {
                continue; // assigned, not set
            }

            const auto words = SettingName::of(e.path);

            REQUIRE_MESSAGE((!words.section.isEmpty() && !words.name.isEmpty()), e.path);
            REQUIRE_MESSAGE((e.type == SettingsSchema::Type::Object) == (SettingShape::of(e.path) != nullptr), e.path);
            form.begin(e, Json(), "All machines", {}, {});
            REQUIRE_MESSAGE((form.value().isNull() == !form.whyNot().isEmpty()), e.path);
        }

        form.begin(*SettingsSchema::find("host_groups"), Json(Json::Array{ "kiosks", "lab" }), "All machines", {}, {});
        UPDRAFT_COMPARE(form.value().dump(), std::string(R"(["kiosks","lab"])"));
    }

    // The form takes what the agent takes, and nothing else: otherwise a machine would drop a signed setting.
    void theFormAgreesWithTheAgent()
    {
        struct Try
        {
            const char* path;
            const char* value;
            bool good;
        };

        const Try tries[] =
        {
            {
                "maintenance_window",
                R"({"start":"22:00","end":"05:00","days":["mon","sun"]})",
                true
            },
            {
                "maintenance_window",
                R"({"start":"25:00","end":"05:00"})",
                false
            },
            {
                "maintenance_window",
                "{}",
                true
            },
            {
                "install_schedule",
                R"({"at":"02:30","duration_minutes":60,"days":["tue"]})",
                true
            },
            {
                "install_schedule",
                R"({"at":"2:99"})",
                false
            },
            {
                "install_schedule",
                R"({"install_at":"2026-12-20T02:00"})",
                true
            },
            {
                "nearby",
                R"({"serve":{"enabled":true,"bind":"10.0.0.5","port":8071}})",
                true
            },
            {
                "nearby",
                R"({"serve":{"enabled":true,"bind":"0.0.0.0"}})",
                false
            },
            {
                "nearby",
                R"({"from":["http://10.0.0.5:8071"]})",
                true
            },
            {
                "nearby",
                R"({"from":["ftp://10.0.0.5"]})",
                false
            },
            {
                "products",
                R"([{"name":"p","repo":"o/r"}])",
                true
            },
            {
                "products",
                R"([{"name":"p","repo":"o"}])",
                false
            },
            {
                "products",
                R"([{"name":"p","package":{"name":"curl"}}])",
                true
            },
            {
                "products",
                R"([{"name":"p","repo":"o/r","install_mode":"ask","health_check":["/bin/true"]}])",
                true
            },
            {
                "collect.entries",
                R"({"logs":["/var/log/*.log"]})",
                true
            },
            {
                "collect.entries",
                R"({"Logs":["/var/log/a"]})",
                false
            },
            {
                "collect.entries",
                R"({"logs":["var/log"]})",
                false
            },
            {
                "collect.entries",
                R"({"logs":[]})",
                false
            },
            {
                "vms.networks",
                R"({"lab":{"libvirt":"bridge:br0"}})",
                true
            },
            {
                "vms.networks",
                R"({"lab":{"libvirt":"br0"}})",
                false
            },
            {
                "vms.networks",
                R"({"lab":{"proxmox":"vmbr0:4095"}})",
                false
            },
            {
                "vms.networks",
                R"({"lab":{"proxmox":"vmbr0:20"}})",
                true
            },
            {
                "terminal.shell",
                R"("/bin/zsh")",
                true
            },
            {
                "terminal.shell",
                R"("zsh")",
                false
            },
            {
                "downloads.hosts",
                R"(["example.com"])",
                true
            },
            {
                "downloads.hosts",
                R"(["example.com/x"])",
                false
            },
            {
                "policy_repo",
                R"("a/b")",
                true
            },
            {
                "policy_repo",
                R"("ab")",
                false
            },
        };

        SettingForm form;

        form.begin(*SettingsSchema::find("products"),
                   *Json::parse(R"([{"name":"p","repo":"o/r"},{"name":"p","repo":"o/s"}])"), "All machines", {}, {});
        REQUIRE(form.whyNot().contains("twice")); // the agent would not say so

        for (const Try& t : tries)
        {
            const auto* found = SettingsSchema::find(t.path);
            const Json parsed = *Json::parse(t.value);

            form.begin(*found, parsed, "All machines", {}, {});

            const std::string what = std::string(t.path) + " " + t.value;

            REQUIRE_MESSAGE(form.whyNot().isEmpty() == t.good, what << ": " << form.whyNot().toStdString());

            if (t.good)
            {
                UPDRAFT_COMPARE(form.value().dump(), parsed.dump()); // nothing is lost on the way through the fields
            }

            Json config =
                *Json::parse(R"({"scope":"user","policy_repo":"a/b","products":[{"name":"p","repo":"o/r"}]})");

            config.set("root_certificate", UPDRAFT_TEST_ROOT);
            SettingsSchema::set(&config, t.path, parsed);

            std::string why;

            REQUIRE_MESSAGE(agent::AgentConfig::fromJson(config.dump(), &why).has_value() == t.good,
                            what << ", the agent: " << why);
        }
    }

    // A setting another window asks for, for one machine: it ends at the question what to sign.
    void aProposedSettingGoesOnToItsSignature()
    {
        JoiningQuickBench bench;

        bench.two();
        bench.desk()->setPlace(ConsoleDesk::Overview);
        emit bench.core.settingWanted(JoiningQuickBench::q(JoiningQuickBench::kHall), "self_service.services",
                                      Json(Json::Array{ "cups" }));
        UPDRAFT_TRY(bench.shown("toApprove"), 10000);
        UPDRAFT_COMPARE(bench.settings()->place(), "machine:" + JoiningQuickBench::q(JoiningQuickBench::kHall));

        const QVariantMap row = bench.settings()->approving()->rows()[0];

        REQUIRE((bench.settings()->approving()->count() == 1 && row["value"].toString().contains("cups") &&
                 row["line"].toString().startsWith("1 machine: ")));
        bench.look("sign-proposed");
        bench.click("yes");
        UPDRAFT_TRY(bench.settings()->waiting() == 0, 10000);

        const Json files = bench.report(JoiningQuickBench::kHall, "Hall")["settings"];

        const auto matches = [](const Json& o)
        {
            return base::Text::contains(o["file"].asString(), "cups");
        };

        REQUIRE(std::any_of(files.array().begin(), files.array().end(), matches));
    }

    // Who may become an administrator without asking is chosen on the machine's accounts, and signed like every setting
    // that gives rights.
    void whoMayBecomeAdministratorIsApproved()
    {
        JoiningQuickBench bench;

        bench.two();
        bench.report(
            JoiningQuickBench::kHall, "Hall", Json(Json::Object{}),
            *Json::parse(
                R"({"type":"accounts","machine":")" + JoiningQuickBench::kHall +
                R"(","report":{"accounts":[{"name":"anna","enabled":"yes","admin":"no"},{"name":"bob","enabled":"yes","admin":"no"},{"name":"it","enabled":"yes","admin":"yes"}]}})"));
        bench.desk()->openMachine(JoiningQuickBench::q(JoiningQuickBench::kHall));

        MachineDetail* one = bench.desk()->machines()->detail();

        UPDRAFT_TRY(one->accounts()->told(), 10000);
        one->setTab(MachineDetail::Accounts);
        QuickLook::settle();
        bench.click("account-it");
        UPDRAFT_TRY(one->accounts()->acts()[2].toMap()["why"].toString() == "It is an administrator already.", 10000);
        bench.click("account-anna");
        bench.click("accountAct-let");
        UPDRAFT_TRY(bench.shown("letSheet") || bench.shown("howLong"), 5000);
        one->accounts()->most()->set(120);
        test::Wait::wait(80);
        bench.look("accounts-let");
        bench.click("yes");
        UPDRAFT_TRY(bench.shown("toApprove"), 10000);

        const QVariantMap row = bench.settings()->approving()->rows()[0];

        REQUIRE_MESSAGE((row["value"].toString().contains("anna") && row["line"].toString().startsWith("1 machine: ")),
                        qPrintable(row["value"].toString()));
        bench.look("accounts-let-sign");
        bench.click("yes");
        UPDRAFT_TRY(bench.settings()->waiting() == 0, 10000);

        const Json files = bench.report(JoiningQuickBench::kHall, "Hall")["settings"];

        const auto matches = [](const Json& o)
        {
            return base::Text::contains(o["file"].asString(), "self_service") &&
                   base::Text::contains(o["file"].asString(), "anna");
        };

        REQUIRE(std::any_of(files.array().begin(), files.array().end(), matches));

        // The next one is added to what is there by then, and who was taken off doesn't come back with somebody else.
        const auto next = [&](const char* account, const char* act)
        {
            bench.desk()->openMachine(JoiningQuickBench::q(JoiningQuickBench::kHall));
            UPDRAFT_TRY(one->accounts()->told(), 10000);
            one->setTab(MachineDetail::Accounts);
            QuickLook::settle();
            bench.click(QStringLiteral("account-") + account);
            bench.click(QStringLiteral("accountAct-") + act);

            if (act == std::string("let"))
            {
                bench.click("yes");
            }

            UPDRAFT_TRY(bench.shown("toApprove"), 10000);

            const QString value = bench.settings()->approving()->rows()[0]["value"].toString();

            bench.click("yes");
            UPDRAFT_TRY(bench.settings()->waiting() == 0 && !bench.shown("toApprove"), 10000);
            return value;
        };

        QString value = next("bob", "let");

        REQUIRE_MESSAGE((value.contains("anna") && value.contains("bob")), qPrintable(value));
        value = next("anna", "unlet");
        REQUIRE_MESSAGE((!value.contains("anna") && value.contains("bob")), qPrintable(value));
        next("bob", "unlet");
        value = next("bob", "let");
        REQUIRE_MESSAGE((!value.contains("anna") && value.contains("bob")), qPrintable(value));
    }

    // The steps of a new fleet's first admin, on a server that approves once its certificate is granted.
    void theChecklistFollowsTheServer()
    {
        JoiningQuickBench bench("olaf", accounts::Role::Admin, false);

        const auto step = [&bench](const QString& key)
        {
            for (const QVariantMap& row : bench.desk()->steps()->rows()->rows())
            {
                if (row.value("key").toString() == key)
                {
                    return row.value("done").toBool() ? QString("done") : QString("open");
                }
            }

            return QString("-");
        };

        bench.desk()->setPlace(ConsoleDesk::Overview);
        UPDRAFT_TRY_COMPARE(step("server"), QString("open"), 5000);
        UPDRAFT_COMPARE(step("factor"), QString("done"));
        UPDRAFT_COMPARE(step("machine"), QString("open"));
        bench.click("step-server");
        REQUIRE(bench.desk()->place() == ConsoleDesk::Keys);
        bench.admit();
        bench.desk()->setPlace(ConsoleDesk::Overview); // asks again, without a visit to that page
        UPDRAFT_TRY_COMPARE(step("server"), QString("done"), 5000);
    }
};

UPDRAFT_CASE(TstJoiningQuick, theChecklistFollowsTheServer)
UPDRAFT_CASE(TstJoiningQuick, machinesJoinAndAreVouchedFor)
UPDRAFT_CASE(TstJoiningQuick, aChangedNameIsAskedAbout)
UPDRAFT_CASE(TstJoiningQuick, aStrangersMachineIsComparedFirst)
UPDRAFT_CASE(TstJoiningQuick, aCodeNeedsAKeyFirst)
UPDRAFT_CASE(TstJoiningQuick, anUnknownServerIsSaidWhereACodeIsMade)
UPDRAFT_CASE(TstJoiningQuick, aCodeComesWithItsSettingsFile)
UPDRAFT_CASE(TstJoiningQuick, settingsInLayers)
UPDRAFT_CASE(TstJoiningQuick, aPersonApprovesWhatCouldRunCode)
UPDRAFT_CASE(TstJoiningQuick, whatIsApprovedIsReadInFull)
UPDRAFT_CASE(TstJoiningQuick, withKeysAndInASmallWindow)
UPDRAFT_CASE(TstJoiningQuick, aViewerIsToldWhy)
UPDRAFT_CASE(TstJoiningQuick, everySettingHasANameAndAFieldThatFits)
UPDRAFT_CASE(TstJoiningQuick, theFormAgreesWithTheAgent)
UPDRAFT_CASE(TstJoiningQuick, aProposedSettingGoesOnToItsSignature)
UPDRAFT_CASE(TstJoiningQuick, whoMayBecomeAdministratorIsApproved)
UPDRAFT_CASE(TstJoiningQuick, howTheSystemsSettingsStand)
