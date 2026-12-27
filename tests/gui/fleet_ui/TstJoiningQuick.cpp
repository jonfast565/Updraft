// "Joining" and "Settings" on the Machines page of the Qt Quick console, against a real in-process fleet server that
// signs. UPDRAFT_SCREENSHOTS=<dir> saves them in light and dark mode. No picture is taken while a code is shown.
#include "../support/QtTestUtil.h"
#include "../support/QuickLook.h"
#include "JoiningQuickBench.h"
#include "support/RootText.h"
#include "support/ThisComputer.h"
#include "updraft/agent/AgentConfig.h"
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
        JoiningQuickBench b;
        b.two();
        b.click("machineViews"); // its middle one
        UPDRAFT_COMPARE(b.desk()->machinesView(), int(ConsoleDesk::JoiningMachines));
        UPDRAFT_COMPARE(b.joining()->waiting(), 2);
        UPDRAFT_COMPARE(b.standing(JoiningQuickBench::kLobby), QString("Joined with your code"));
        b.look("joining");

        // All with one click, but their names are shown first. "Cancel" changes nothing.
        b.click("vouchAll");
        UPDRAFT_TRY(b.shown("namesSheet") || b.shown("names"), 5000);
        QStringList names;

        for (const auto& r : b.joining()->names()->rows()->rows())
        {
            names << r.value("text").toString();
        }

        REQUIRE((names.contains("“Lobby”") && names.contains("“Hall”") && b.joining()->names()->count() == 2));
        b.look("joining-names");
        b.click("no");
        UPDRAFT_COMPARE(b.standing(JoiningQuickBench::kLobby), QString("Joined with your code"));
        // A name the server swaps while it is being read is not signed.
        b.joining()->vouchAll();
        b.report(JoiningQuickBench::kLobby, "Vault");
        b.reload();
        UPDRAFT_TRY(b.nameOf(JoiningQuickBench::kLobby) == "Vault", 10000);
        b.joining()->vouchTicked();
        UPDRAFT_COMPARE(b.standing(JoiningQuickBench::kLobby), QString("Joined with your code"));
        b.report(JoiningQuickBench::kLobby, "Lobby");
        b.reload();
        UPDRAFT_TRY(b.nameOf(JoiningQuickBench::kLobby) == "Lobby", 10000);
        b.click("vouchAll");
        b.click("yes");
        UPDRAFT_TRY(b.standing(JoiningQuickBench::kLobby) == "Vouched for by Sam" &&
                        b.standing(JoiningQuickBench::kHall) == "Vouched for by Sam",
                    10000);
        UPDRAFT_TRY(!b.shown("vouchAll") && b.joining()->waiting() == 0, 5000);

        // Shut out, let in, and joining again: asked first, "Cancel" has the keyboard.
        b.choose(JoiningQuickBench::kHall);
        REQUIRE(!b.shown("vouch"));
        b.click("shut");
        UPDRAFT_TRY_COMPARE(b.focus(), QString("no"), 5000);
        b.look("joining-shut");
        b.key(Qt::Key_Return);
        UPDRAFT_COMPARE(b.standing(JoiningQuickBench::kHall), QString("Vouched for by Sam"));
        b.click("shut");
        b.click("yes");
        UPDRAFT_TRY(b.standing(JoiningQuickBench::kHall) == "Shut out", 10000);
        UPDRAFT_COMPARE(b.text("shut"), QString("Let in"));
        b.click("shut");
        UPDRAFT_TRY(b.standing(JoiningQuickBench::kHall) == "Vouched for by Sam", 10000);
        b.click("again");
        b.click("yes");
        UPDRAFT_TRY(b.standing(JoiningQuickBench::kHall) == "May join again", 10000);
    }

    // Under another name than the one vouched for: the server could have swapped two of them.
    void aChangedNameIsAskedAbout()
    {
        JoiningQuickBench b;
        b.two();
        b.core.joinDesk()->vouch(
            { JoiningQuickBench::q(JoiningQuickBench::kLobby), JoiningQuickBench::q(JoiningQuickBench::kHall) });
        UPDRAFT_TRY(b.joining()->waiting() == 0 && b.standing(JoiningQuickBench::kHall) == "Vouched for by Sam", 10000);
        b.report(JoiningQuickBench::kLobby, "Hall");
        b.report(JoiningQuickBench::kHall, "Lobby");
        b.reload();
        b.desk()->setMachinesView(ConsoleDesk::JoiningMachines);
        UPDRAFT_TRY(b.standing(JoiningQuickBench::kLobby) == "Vouched for as “Lobby”" &&
                        b.standing(JoiningQuickBench::kHall) == "Vouched for as “Hall”",
                    10000);
        UPDRAFT_COMPARE(b.joining()->waiting(), 2);
        UPDRAFT_COMPARE(b.joining()->fitting(), 0);
        b.choose(JoiningQuickBench::kLobby);
        UPDRAFT_COMPARE(b.joining()->tone(), int(ui_style::Tone::Warning));
        UPDRAFT_TRY(!b.shown("vouchAll") && b.text("vouch") == "Vouch…", 5000);
        b.look("joining-renamed");
        b.click("vouch");
        UPDRAFT_COMPARE(b.joining()->names()->rows()->rows()[0].value("text").toString(),
                        QString("“Hall”, until now “Lobby”"));
        b.look("joining-renamed-asked");
        b.click("no");
        UPDRAFT_COMPARE(b.standing(JoiningQuickBench::kLobby), QString("Vouched for as “Lobby”"));

        // Several at once: none is ticked, and only what is ticked is signed.
        b.click("vouchNames");
        REQUIRE((b.joining()->names()->rows()->count() == 2 && b.joining()->names()->count() == 0 && !b.on("yes")));
        b.joining()->vouchTicked();
        UPDRAFT_COMPARE(b.joining()->waiting(), 2);
        b.joining()->names()->toggle(JoiningQuickBench::q(JoiningQuickBench::kLobby));
        b.click("yes");
        UPDRAFT_TRY(b.standing(JoiningQuickBench::kLobby) == "Vouched for by Sam", 10000);
        UPDRAFT_COMPARE(b.standing(JoiningQuickBench::kHall), QString("Vouched for as “Hall”"));
        UPDRAFT_COMPARE(b.joining()->waiting(), 1);
    }

    void aStrangersMachineIsComparedFirst()
    {
        JoiningQuickBench b;
        b.stranger(JoiningQuickBench::kLobby);
        b.core.joinDesk()->load();
        b.desk()->setMachinesView(ConsoleDesk::JoiningMachines);
        UPDRAFT_TRY(b.standing(JoiningQuickBench::kLobby) == "Not vouched for", 10000);
        REQUIRE(!b.shown("vouchAll"));
        b.choose(JoiningQuickBench::kLobby);
        const QString print =
            JoiningQuickBench::q(KeyFingerprint::of(b.machines.at(JoiningQuickBench::kLobby).publicKey));
        UPDRAFT_COMPARE(b.text("fingerprint"), print);
        UPDRAFT_COMPARE(b.text("vouch"), QString("Vouch…"));
        b.click("vouch");
        UPDRAFT_TRY_COMPARE(b.focus(), QString("givenPrint"), 5000);
        UPDRAFT_COMPARE(b.text("askedPrint"), print);
        REQUIRE(!b.on("yes"));
        b.type("givenPrint", "not it");
        REQUIRE((!b.on("yes") && !b.joining()->givenProblem().isEmpty()));
        b.type("givenPrint", print.left(63)); // almost is not enough
        REQUIRE(!b.on("yes"));
        b.type("givenPrint", QString(64, '0'));
        REQUIRE((!b.on("yes") && b.joining()->givenProblem().contains("not the fingerprint")));
        b.joining()->vouchAsked(); // also not past the button
        UPDRAFT_COMPARE(b.standing(JoiningQuickBench::kLobby), QString("Not vouched for"));
        b.look("joining-compare");
        b.type("givenPrint", print);
        b.key(Qt::Key_Return);

        if (b.shown("givenPrint"))
        {
            b.click("yes");
        }

        UPDRAFT_TRY(b.standing(JoiningQuickBench::kLobby) == "Vouched for by Sam", 10000);
    }

    // The open half goes to the server, the secret one is shown once.
    // What this computer lacks is said before anything is filled in, with the way to it.
    void aCodeNeedsAKeyFirst()
    {
        JoiningQuickBench b;
        KeyRing::use(std::make_unique<KeyRing>(std::make_shared<secret_store::MemoryStore>(), std::string()));
        b.desk()->addMachine();
        UPDRAFT_TRY(b.shown("codeMissing"), 5000);
        REQUIRE((b.text("codeMissing").contains("approval key") && !b.on("yes")));
        b.look("new-code-no-key");
        b.click("codeFix");
        UPDRAFT_COMPARE(b.desk()->place(), int(ConsoleDesk::Settings));
        UPDRAFT_COMPARE(b.desk()->settings()->chosen(), QString("keys"));
        test::ThisComputer::forget();
        b.desk()->addMachine();
        UPDRAFT_TRY(b.text("codeMissing").contains("root certificate"), 5000);
    }

    void aCodeComesWithItsSettingsFile()
    {
        JoiningQuickBench b;
        b.desk()->setMachinesView(ConsoleDesk::JoiningMachines);
        UPDRAFT_TRY(b.core.joinDesk()->oldPort() > 0, 10000);
        QStringList notices;
        const auto onNotice = [&](const QString& text)
        {
            notices << text;
        };

        QObject::connect(&b.core, &ConsoleCore::notice, &b.client, onNotice);

        for (const bool old : { false, true })
        {
            b.click("newCode");
            UPDRAFT_TRY_COMPARE(b.focus(), QString("codeName"), 5000);
            b.type("codeDays", "0");
            REQUIRE((!b.on("yes") && !b.joining()->form()->daysProblem().isEmpty()));
            b.type("codeDays", "3");

            if (old)
            {
                b.click("codeOld");
            }

            REQUIRE(b.on("codeUses") == !old);
            b.look(old ? "new-code-old" : "new-code");
            b.click("yes");
            UPDRAFT_TRY(b.shown("copyCode"), 10000);
            const QString code = b.text("code");
            const QString file = b.files.filePath(old ? "config.jsn" : "agent.json");
            REQUIRE((!code.isEmpty() && b.text("command").contains(code) == !old));
            UPDRAFT_COMPARE(QuickLook::unnamed(b.w()), QString());
            b.click("copyCode");
            UPDRAFT_COMPARE(QGuiApplication::clipboard()->text(), code);
            QGuiApplication::clipboard()->clear();
            const auto ask = [&](const QString& suggestion)
            {
                REQUIRE(file.endsWith(suggestion));
                return file;
            };

            b.joining()->form()->setAskFile(ask);
            b.click("saveCode");
            const std::string text = base::Fs::readFile(file.toStdString(), 1 << 20).value();
#ifndef _WIN32 // there it is an access list, which Qt does not show (tst_base_fstime)
            UPDRAFT_COMPARE(int(QFile::permissions(file) &
                                (QFile::ReadGroup | QFile::ReadOther | QFile::WriteGroup | QFile::WriteOther)),
                            0);
#endif

            std::string why;
            if (old)
            {
                const auto c = legacy::Config::fromJson(text, legacy::Paths(legacy::Paths::Style::Windows), &why);
                REQUIRE_MESSAGE(c, why);
                REQUIRE((c->report.commands && c->report.identify));
                REQUIRE(
                    (c->enrolCode == code.toStdString() &&
                     c->report.server->text() == "http://127.0.0.1:" + std::to_string(b.s->server().oldClientsPort())));
            }
            else
            {
                const Json o = *Json::parse(text);
                UPDRAFT_COMPARE(o["report"]["url"].asString(), b.s->base() + "/v1/report");
                UPDRAFT_COMPARE(o["enrol_code"].asString(), code.toStdString());
                REQUIRE((o["report"]["commands"].asBool() && o["report"]["live"].asBool() &&
                         o["report"]["identify"].asBool()));
            }

            b.click("codeDone");
            UPDRAFT_TRY(!b.shown("codeDone"), 5000);
            UPDRAFT_COMPARE(b.joining()->form()->code(), QString()); // forgotten
            const std::string listed = b.s->call("GET", "/admin/enrolment", b.admin).text;
            REQUIRE(listed.find(code.toStdString()) == std::string::npos);

            for (const QString& n : notices)
            {
                REQUIRE(!n.contains(code));
            }
        }

        UPDRAFT_TRY(b.core.joinDesk()->codes().size() == 2, 10000);
        b.look("joining-codes");
        b.click("removeCode");
        b.click("yes");
        UPDRAFT_TRY(b.joining()->list()->count() == 1, 10000);
    }

    void settingsInLayers()
    {
        JoiningQuickBench b;
        b.two();
        b.desk()->setMachinesView(ConsoleDesk::SettingsOfMachines);
        UPDRAFT_TRY(b.shown("settings"), 10000);
        b.settings()->choose("check_interval_minutes");
        b.click("changeSetting");
        UPDRAFT_TRY_COMPARE(b.focus(), QString("settingText"), 5000);
        b.type("settingText", "2");
        REQUIRE((!b.on("yes") && !b.settings()->form()->problem().isEmpty()));
        b.look("setting-number");
        b.type("settingText", "30");
        b.click("yes");
        UPDRAFT_TRY(b.setting("check_interval_minutes", "value") == "30" && !b.shown("settingText"), 10000);
        const auto flag = [](int option)
        {
            return [option](SettingForm* f)
            {
                f->setOption(option);
            };
        };

        b.settings()->open({ "group", "kiosks" });
        b.change("terminal.enabled", flag(1));
        b.settings()->open({ "group", "lab" });
        b.change("terminal.enabled", flag(0));
        REQUIRE((b.on("groupUp") && !b.on("groupDown")));
        b.click("groupUp");
        UPDRAFT_TRY(b.on("groupDown") && !b.on("groupUp"), 10000);

        // The machine takes them with its next report, and says what it did. From its details there is a way to its
        // settings.
        const Json got = b.report(JoiningQuickBench::kLobby, "Lobby")["settings"];
        REQUIRE(got.size() == 1);
        const Json file = *Json::parse(got[0]["file"].asString());
        b.report(JoiningQuickBench::kLobby, "Lobby",
                 Json()
                     .set("everyday", file["serial"])
                     .set("protected", 0)
                     .set("locks", Json(Json::Array{ "terminal" }))
                     .set("ignored", Json(Json::Array{ "check_interval_minutes" })));
        b.desk()->openMachine(JoiningQuickBench::q(JoiningQuickBench::kLobby));
        UPDRAFT_COMPARE(b.desk()->machinesView(), int(ConsoleDesk::AllMachines));
        b.click("more");
        UPDRAFT_TRY(b.shown("menuSettings"), 5000);
        b.click("menuSettings");
        UPDRAFT_COMPARE(b.settings()->place(), "machine:" + JoiningQuickBench::q(JoiningQuickBench::kLobby));
        UPDRAFT_TRY(b.text("settingsStanding") == "In force", 10000);
        UPDRAFT_COMPARE(b.setting("terminal.enabled", "note"), QString("Locked there"));
        UPDRAFT_COMPARE(b.setting("check_interval_minutes", "note"), QString("Not possible there"));
        b.settings()->open({ "machine", JoiningQuickBench::q(JoiningQuickBench::kHall) });
        UPDRAFT_TRY(b.setting("check_interval_minutes", "from") == "All machines", 10000);
        UPDRAFT_COMPARE(b.setting("check_interval_minutes", "value"), QString("30"));
        UPDRAFT_COMPARE(b.setting("terminal.enabled", "value"), QString("Off"));
        UPDRAFT_COMPARE(b.setting("terminal.enabled", "from"), QString("Group kiosks"));
        b.change("terminal.enabled", flag(0));
        UPDRAFT_COMPARE(b.setting("terminal.enabled", "from"), QString("This machine"));
        b.look("machine-settings");
        const int all = b.settings()->settings()->count();
        b.click("onlySet");
        REQUIRE((b.settings()->settings()->count() < all && b.settings()->settings()->rowOf("terminal.enabled") >= 0));
        b.look("machine-settings-only-set");
        b.click("onlySet");
        b.type("settingSearch", "remote desktop");
        REQUIRE((b.settings()->settings()->rowOf("terminal.enabled") < 0 &&
                 b.settings()->settings()->rowOf("desktop.ask") >= 0));
        b.type("settingSearch", "");
        b.settings()->choose("terminal.enabled");
        b.click("clearSetting");
        b.click("yes");
        UPDRAFT_TRY(b.setting("terminal.enabled", "from") == "Group kiosks", 10000);
        UPDRAFT_TRY_COMPARE(b.text("whyNotChange"), QString("It is not set here."), 5000);

        // A category counts more than all machines, and less than a group.
        const auto sorted = b.s->call(
            "PUT", "/admin/machine-categories", b.admin,
            Json()
                .set("categories",
                     *Json::parse(R"([{"id":"site","name":"Site","values":[{"id":"berlin","name":"Berlin"}]}])"))
                .set("revision", b.s->call("GET", "/admin/machine-categories", b.admin).body["revision"]));
        REQUIRE_MESSAGE(sorted.status == 200, sorted.text);
        REQUIRE(b.post("/admin/machine-categories/values",
                       Json()
                           .set("machines", Json(Json::Array{ Json(JoiningQuickBench::kHall) }))
                           .set("set", Json().set("site", "berlin")))
                    .status == 200);
        b.core.sorting()->load();
        UPDRAFT_TRY(b.core.sorting()->isValue("site.berlin"), 10000);
        b.click("addPlace");
        b.settings()->setOfferKind(MachineSettingsDesk::Categories);
        UPDRAFT_TRY(b.shown("offer-category:site.berlin"), 5000);
        b.look("settings-for");
        b.click("offer-category:site.berlin");
        UPDRAFT_COMPARE(b.settings()->name(), QString("Site: Berlin"));
        const auto fill = [](SettingForm* f)
        {
            f->setText("45");
        };

        b.change("check_interval_minutes", fill);
        REQUIRE(!b.shown("groupUp")); // they go in the order of the categories
        b.settings()->choose("host_groups");
        REQUIRE(!b.settings()->whyNotChange().isEmpty());
        b.settings()->open({ "machine", JoiningQuickBench::q(JoiningQuickBench::kHall) });
        UPDRAFT_TRY(b.setting("check_interval_minutes", "from") == "Site: Berlin", 10000);
    }

    // What the machines say about the settings of their operating system, for all of them and for one.
    void howTheSystemsSettingsStand()
    {
        JoiningQuickBench b;
        b.two();
        b.desk()->setMachinesView(ConsoleDesk::SettingsOfMachines);
        UPDRAFT_TRY(b.shown("settings"), 10000);
        const auto fill = [](SettingForm* f)
        {
            f->setOption(0);
        };

        b.change("system.firewall", fill);
        UPDRAFT_COMPARE(b.setting("system.firewall", "value"), QString("On"));
        UPDRAFT_COMPARE(b.setting("system.firewall", "note"), QString("“These settings” is off"));
        const auto chooseOption = [](SettingForm* f)
        {
            f->setOption(2);
        };

        b.change("system.apply", chooseOption);
        const auto system = [&](const std::string& id, const char* states)
        {
            b.report(
                id, id == JoiningQuickBench::kLobby ? "Lobby" : "Hall", Json(Json::Object{}),
                Json()
                    .set("type", "system")
                    .set("machine", id)
                    .set("report",
                         Json().set("at", id).set("states", *Json::parse(states)).set("events", Json(Json::Array{}))));
        };

        system(JoiningQuickBench::kLobby, R"({"firewall":{"state":"in-place"}})");
        system(JoiningQuickBench::kHall, R"j({"firewall":{"state":"failed","why":"no-rule: sshd (22/tcp)"}})j");
        b.settings()->retry();
        UPDRAFT_TRY(b.setting("system.firewall", "note") == "Not in place on 1 of 2", 10000);
        b.settings()->choose("system.firewall");
        UPDRAFT_TRY_COMPARE(b.text("stand-firewall"), QString("In place on 1, could not be set on 1"), 5000);
        UPDRAFT_COMPARE(b.text("stand-" + JoiningQuickBench::q(JoiningQuickBench::kHall)),
                        QString("Could not be set: it would cut off sshd (22/tcp)"));
        b.type("settingSearch", "operating system");
        QTest::mouseMove(b.w(), { 5, 5 }); // off the rows, whose tip would be in the pictures
        b.look("settings-system");
        b.click("standsAt-" + JoiningQuickBench::q(JoiningQuickBench::kHall));
        UPDRAFT_COMPARE(b.settings()->place(), "machine:" + JoiningQuickBench::q(JoiningQuickBench::kHall));
        UPDRAFT_TRY(b.setting("system.firewall", "note") == "Could not be set", 10000);
        b.settings()->open({ "group", "kiosks" });
        UPDRAFT_COMPARE(b.setting("system.firewall", "note"), QString("Not in place on 1 of 2"));
        b.settings()->open({ "group", "lab" });
        UPDRAFT_COMPARE(b.setting("system.firewall", "note"), QString());
        b.settings()->open({ "group", "kiosks" });
        const auto form = [&](const QString& path, const std::vector<std::pair<QString, QString>>& parts)
        {
            b.settings()->choose(path);
            b.settings()->change();
            UPDRAFT_TRY(b.shown("yes"), 5000);
            b.settings()->form()->add();

            for (const auto& [key, text] : parts)
            {
                b.settings()->form()->setPart(key, text);
            }

            QuickLook::settle();
            b.look("setting-" + path);
            b.settings()->form()->close();
            UPDRAFT_TRY(!b.shown("yes"), 5000);
        };

        form("system.files",
        {
            { "name", "motd" },
            { "path", "/etc/motd" },
            { "text", "Welcome.\nThis computer belongs to the library." }
        });
        form("system.services", { { "name", "web" }, { "service", "nginx" } });
        form("system.registry", { { "name", "lock" } });
        b.desk()->openMachine(JoiningQuickBench::q(JoiningQuickBench::kHall));
        UPDRAFT_TRY(b.shown("system-firewall"), 10000);
        b.look("machine-system");
    }

    // What could run code waits until a person has read and signed it.
    void aPersonApprovesWhatCouldRunCode()
    {
        JoiningQuickBench b;
        b.two();
        b.desk()->setMachinesView(ConsoleDesk::SettingsOfMachines);
        UPDRAFT_TRY(b.shown("settings"), 10000);
        b.settings()->choose("terminal.shell");
        b.click("changeSetting");
        REQUIRE(b.settings()->form()->byPerson());
        b.type("settingText", "zsh");
        REQUIRE(!b.on("yes")); // the agent takes a whole path only
        b.type("settingText", "/bin/zsh");
        b.click("yes");
        UPDRAFT_TRY(b.shown("approveSettings"), 10000);
        UPDRAFT_COMPARE(b.text("approveSettings"), QString("Approve for 2 machines…"));
        b.click("approveSettings");
        UPDRAFT_TRY(b.shown("toApprove"), 10000);
        UPDRAFT_COMPARE(b.settings()->approving()->count(), 1);
        const QVariantMap row = b.settings()->approving()->rows()[0];
        REQUIRE((row["value"] == "/bin/zsh" && row["line"].toString().startsWith("2 machines: ")));
        b.look("sign-settings");
        b.click("no");
        UPDRAFT_COMPARE(b.settings()->waiting(), 2);
        b.click("approveSettings");
        UPDRAFT_TRY(b.shown("toApprove"), 10000);
        b.click("yes");
        UPDRAFT_TRY(!b.shown("approveSettings"), 10000);
        const Json approvedOnes = b.report(JoiningQuickBench::kHall, "Hall")["settings"];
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
        JoiningQuickBench b;
        b.two();
        b.w()->resize(b.w()->minimumSize());
        test::Wait::wait(100);
        b.desk()->setMachinesView(ConsoleDesk::JoiningMachines);
        b.look("joining-small");
        REQUIRE(b.reach("joining"));
        const QString first = b.joining()->chosen();
        b.key(Qt::Key_Down);
        REQUIRE(b.joining()->chosen() != first);
        REQUIRE(b.reach("vouch"));
        const std::string id = b.joining()->chosen().section(u':', 1).toStdString();
        b.key(Qt::Key_Space);
        UPDRAFT_TRY(b.standing(id) == "Vouched for by Sam", 10000);
        b.desk()->setMachinesView(ConsoleDesk::SettingsOfMachines);
        UPDRAFT_TRY(b.shown("settings"), 10000);
        b.look("settings-small");
        REQUIRE(b.reach("settings"));
        b.settings()->choose("maintenance_window");
        b.key(Qt::Key_Return);
        UPDRAFT_TRY(b.shown("part-start"), 5000);
        REQUIRE(b.reach("part-start"));
        b.type("part-start", "25:00");
        REQUIRE((b.focus() == "part-start" && !b.on("yes"))); // typing keeps the field
        b.type("part-start", "22:00");
        b.type("part-end", "05:00");
        b.click("day-mon");
        b.look("setting-parts-small");
        b.click("yes");
        UPDRAFT_TRY(b.setting("maintenance_window", "value") == "Mon, 22:00 to 05:00", 10000);
        b.settings()->choose("products");
        b.settings()->change();
        UPDRAFT_TRY(b.shown("addEntry"), 5000);
        b.click("addEntry");
        b.look("setting-products-small");
        b.key(Qt::Key_Escape);
        UPDRAFT_TRY(!b.shown("addEntry"), 5000);
    }

    void aViewerIsToldWhy()
    {
        JoiningQuickBench b("vera", Role::Viewer);
        b.desk()->setMachinesView(ConsoleDesk::JoiningMachines);
        UPDRAFT_COMPARE(b.joining()->state(), int(JoiningDesk::NotAllowed));
        REQUIRE((!b.on("newCode") && !b.joining()->words().isEmpty()));
        b.look("joining-viewer");
        b.desk()->setMachinesView(ConsoleDesk::SettingsOfMachines);
        UPDRAFT_COMPARE(b.settings()->state(), int(MachineSettingsDesk::NotAllowed));
        b.look("settings-viewer");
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
            const auto* e = SettingsSchema::find(t.path);
            const Json v = *Json::parse(t.value);
            form.begin(*e, v, "All machines", {}, {});
            const std::string what = std::string(t.path) + " " + t.value;
            REQUIRE_MESSAGE(form.whyNot().isEmpty() == t.good, what << ": " << form.whyNot().toStdString());

            if (t.good)
            {
                UPDRAFT_COMPARE(form.value().dump(), v.dump()); // nothing is lost on the way through the fields
            }

            Json config =
                *Json::parse(R"({"scope":"user","policy_repo":"a/b","products":[{"name":"p","repo":"o/r"}]})");
            config.set("root_certificate", UPDRAFT_TEST_ROOT);
            SettingsSchema::set(&config, t.path, v);
            std::string why;
            REQUIRE_MESSAGE(agent::AgentConfig::fromJson(config.dump(), &why).has_value() == t.good,
                            what << ", the agent: " << why);
        }
    }

    // A setting another window asks for, for one machine: it ends at the question what to sign.
    void aProposedSettingGoesOnToItsSignature()
    {
        JoiningQuickBench b;
        b.two();
        b.desk()->setPlace(ConsoleDesk::Overview);
        emit b.core.settingWanted(JoiningQuickBench::q(JoiningQuickBench::kHall), "self_service.services",
                                  Json(Json::Array{ "cups" }));
        UPDRAFT_TRY(b.shown("toApprove"), 10000);
        UPDRAFT_COMPARE(b.settings()->place(), "machine:" + JoiningQuickBench::q(JoiningQuickBench::kHall));
        const QVariantMap row = b.settings()->approving()->rows()[0];
        REQUIRE((b.settings()->approving()->count() == 1 && row["value"].toString().contains("cups") &&
                 row["line"].toString().startsWith("1 machine: ")));
        b.look("sign-proposed");
        b.click("yes");
        UPDRAFT_TRY(b.settings()->waiting() == 0, 10000);
        const Json files = b.report(JoiningQuickBench::kHall, "Hall")["settings"];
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
        JoiningQuickBench b;
        b.two();
        b.report(
            JoiningQuickBench::kHall, "Hall", Json(Json::Object{}),
            *Json::parse(
                R"({"type":"accounts","machine":")" + JoiningQuickBench::kHall +
                R"(","report":{"accounts":[{"name":"anna","enabled":"yes","admin":"no"},{"name":"bob","enabled":"yes","admin":"no"},{"name":"it","enabled":"yes","admin":"yes"}]}})"));
        b.desk()->openMachine(JoiningQuickBench::q(JoiningQuickBench::kHall));
        MachineDetail* one = b.desk()->machines()->detail();
        UPDRAFT_TRY(one->accounts()->told(), 10000);
        one->setTab(MachineDetail::Accounts);
        QuickLook::settle();
        b.click("account-it");
        UPDRAFT_TRY(one->accounts()->acts()[2].toMap()["why"].toString() == "It is an administrator already.", 10000);
        b.click("account-anna");
        b.click("accountAct-let");
        UPDRAFT_TRY(b.shown("letSheet") || b.shown("howLong"), 5000);
        one->accounts()->most()->set(120);
        test::Wait::wait(80);
        b.look("accounts-let");
        b.click("yes");
        UPDRAFT_TRY(b.shown("toApprove"), 10000);
        const QVariantMap row = b.settings()->approving()->rows()[0];
        REQUIRE_MESSAGE((row["value"].toString().contains("anna") && row["line"].toString().startsWith("1 machine: ")),
                        qPrintable(row["value"].toString()));
        b.look("accounts-let-sign");
        b.click("yes");
        UPDRAFT_TRY(b.settings()->waiting() == 0, 10000);
        const Json files = b.report(JoiningQuickBench::kHall, "Hall")["settings"];
        const auto matches = [](const Json& o)
        {
            return base::Text::contains(o["file"].asString(), "self_service") &&
                   base::Text::contains(o["file"].asString(), "anna");
        };

        REQUIRE(std::any_of(files.array().begin(), files.array().end(), matches));

        // The next one is added to what is there by then, and who was taken off doesn't come back with somebody else.
        const auto next = [&](const char* account, const char* act)
        {
            b.desk()->openMachine(JoiningQuickBench::q(JoiningQuickBench::kHall));
            UPDRAFT_TRY(one->accounts()->told(), 10000);
            one->setTab(MachineDetail::Accounts);
            QuickLook::settle();
            b.click(QStringLiteral("account-") + account);
            b.click(QStringLiteral("accountAct-") + act);

            if (act == std::string("let"))
            {
                b.click("yes");
            }

            UPDRAFT_TRY(b.shown("toApprove"), 10000);
            const QString value = b.settings()->approving()->rows()[0]["value"].toString();
            b.click("yes");
            UPDRAFT_TRY(b.settings()->waiting() == 0 && !b.shown("toApprove"), 10000);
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
};

UPDRAFT_CASE(TstJoiningQuick, machinesJoinAndAreVouchedFor)
UPDRAFT_CASE(TstJoiningQuick, aChangedNameIsAskedAbout)
UPDRAFT_CASE(TstJoiningQuick, aStrangersMachineIsComparedFirst)
UPDRAFT_CASE(TstJoiningQuick, aCodeNeedsAKeyFirst)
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
