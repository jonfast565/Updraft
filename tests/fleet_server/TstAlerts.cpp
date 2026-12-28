// Alerts: when the server raises one and when it ends, who hears of it and when, and that a mail server that is gone
// neither loses one nor holds anything up. The clock is the suite's; the mail server is on this computer.
#include "../../apps/updraft-fleet-server/ExceptionStore.h"
#include "../../apps/updraft-fleet-server/FleetServer.h"
#include "../../apps/updraft-fleet-server/ForgottenMachines.h"
#include "../../apps/updraft-fleet-server/MachineAbout.h"
#include "../../apps/updraft-fleet-server/TrustWatch.h"
#include "../accounts/AccountsServer.h"
#include "AlertsBench.h"
#include "Store.h"
#include "support/Bytes.h"
#include "support/DeadlineTimer.h"
#include "support/ElapsedTimer.h"
#include "support/Env.h"
#include "support/Fetch.h"
#include "support/Log.h"
#include "support/MailSink.h"
#include "support/Process.h"
#include "support/Random.h"
#include "support/Regex.h"
#include "support/RegexMatch.h"
#include "support/RegexMatchIterator.h"
#include "support/Sys.h"
#include "support/TempDir.h"
#include "support/TestFleet.h"
#include "support/TestMachines.h"
#include "support/TestUtil.h"
#include "support/Uuid.h"
#include "updraft/base/LocalTime.h"
#include "updraft/base/Text.h"
#include "updraft/fleet/Diagnostic.h"
#include "updraft/fleet/RuleLanguage.h"
#include "updraft/fleet/Token.h"
#include "updraft/fleet/TrustReach.h"

using namespace updraft;
using base::Json;
using base::Text;
using fleet::AlertSettings;
using test::MailSink;
using test::Store;
using std::chrono::minutes;

class TstAlerts
{
public:
    void settingsAreReadWholeAndKeepTheirSecrets()
    {
        AlertSettings settings;
        settings.contact = { true, 20, "server" };

        settings.rules =
        {
            {
                "disk",
                15
            }
        };

        settings.quiet = { true, "22:00", "07:00" };

        settings.mail =
        {
            true,
            "smtp.example.com",
            587,
            "starttls",
            "ann",
            "PASSWORD-1",
            false,
            "u@example.com",
            {
                "a@example.com"
            }
        };

        settings.webhook = { true, "https://hook.example.com/x", "0123456789abcdef", false };
        REQUIRE_MESSAGE(settings.problem().empty(), settings.problem().c_str());

        std::string why;

        REQUIRE(AlertSettings::read(settings.toJson(true), &why) == settings);

        const std::string shown = settings.toJson(false).dump();

        REQUIRE((!Text::contains(shown, "PASSWORD") && !Text::contains(shown, "0123456789abcdef") &&
                 Text::contains(shown, "password_set")));

        for (const char* bad :
             {
                 R"({"contact":{"on":"yes"}})", R"({"contact":{"minutes":-1}})", R"({"contact":{"minutes":1.5}})",
                 R"({"rules":[{"rule":"a"},{"rule":"a"}]})", R"({"rules":[{"rule":""}]})",
                 R"({"rules":[{"rule":"a","minutes":99999}]})", R"({"mail":{"to":"a@b"}})", R"({"mail":[]})",
                 R"({"nonsense":1})", R"({"quiet":{"until":"x"}})", "[]"
             })
        {
            REQUIRE_MESSAGE(!AlertSettings::read(*Json::parse(bad), &why), bad);
        }

        // what the form sends back has no secrets: they stay, but the password only for the account it was given for
        const auto again = [&](const std::function<void(AlertSettings&)>& change)
        {
            AlertSettings next = *AlertSettings::read(settings.toJson(false), &why);

            change(next);
            next.keepSecrets(settings);
            return next;
        };

        const auto command = [](AlertSettings&) {};

        UPDRAFT_COMPARE(again(command).mail.password, std::string("PASSWORD-1"));

        const auto changeNothing = [](AlertSettings&) {};

        UPDRAFT_COMPARE(again(changeNothing).webhook.secret, std::string("0123456789abcdef"));

        const auto changeServer = [](AlertSettings& n)
        {
            n.mail.server = "mail.elsewhere.example";
        };

        const auto changePort = [](AlertSettings& n)
        {
            n.mail.port = 25;
        };

        const auto changeUser = [](AlertSettings& n)
        {
            n.mail.user = "bo";
        };

        const auto changeSecurity = [](AlertSettings& n)
        {
            n.mail.security = "tls";
        };

        for (const auto& change :
             std::vector<std::function<void(AlertSettings&)>>{ changeServer, changePort, changeUser, changeSecurity })
        {
            const AlertSettings next = again(change);

            REQUIRE(next.mail.password.empty());
            REQUIRE(Text::contains(next.problem(), "password"));
        }
    }

    void problemsAreSaidAtTheirField()
    {
        using F = AlertSettings::Field;
        AlertSettings settings;

        UPDRAFT_COMPARE(settings.problem(), std::string()); // nothing on, nothing wrong
        settings.contact = { true, 1, "Not a tag" };
        settings.quiet = { true, "7:00", "24:00" };
        settings.mail.on = settings.webhook.on = true;
        settings.mail.security = "none";
        settings.mail.server = "smtp.example.com";
        settings.mail.user = "ann";
        settings.webhook.url = "http://example.com/";

        for (const F f :
        {
            F::ContactMinutes, F::ContactTag, F::QuietFrom, F::QuietTo, F::MailSecurity, F::MailPassword, F::MailFrom,
            F::MailTo, F::WebhookUrl, F::WebhookSecret
        })
        {
            REQUIRE_MESSAGE(!settings.problem(f).empty(), int(f));
        }

        settings.quiet = { true, "22:00", "07:00" };

        for (const auto& [at, quiet] : std::vector<std::pair<int, bool>>
        {
            { 21 * 60 + 59, false },
            { 22 * 60, true },
            { 0, true },
            { 6 * 60 + 59, true },
            { 7 * 60, false }
        })
        {
            UPDRAFT_COMPARE(settings.quietAt(at), quiet);
        }

        settings.quiet = { true, "12:00", "13:00" };
        REQUIRE((settings.quietAt(12 * 60 + 30) && !settings.quietAt(13 * 60) && !settings.quietAt(3 * 60)));
    }

    // Unknown neither raises nor ends; a pass does; what a person changed ends it silently.
    void aRuleRaisesAndEnds()
    {
        for (const std::string& url : Store::urls())
        {
            AlertsBench bench(url);

            bench.set.rules =
            {
                {
                    "disk",
                    10
                }
            };

            bench.apply();
            bench.report(Store::kMachine, "Low", 4);
            bench.report(Store::kOther, "Roomy", 400);
            bench.pass(1);
            REQUIRE(bench.raised().empty()); // not long enough
            bench.pass(10);
            UPDRAFT_COMPARE(bench.raised().size(), std::size_t(1));
            UPDRAFT_COMPARE(bench.raised()[0].machine, Store::kMachine);
            REQUIRE(Text::contains(bench.raised()[0].evidence, "4"));
            REQUIRE(bench.s.reports->store(Json(Json::Array
            {
                AlertsBench::telemetry(Store::kMachine, "Low",
                                       Json().set("cpu.percent", 1))
            }),
                                           bench.now) == 1); // no word of the disk
            bench.desk->heard(Store::kMachine, bench.now);
            bench.pass(1);
            UPDRAFT_COMPARE(bench.raised().size(), std::size_t(1));
            bench.report(Store::kMachine, "Low", 40);
            bench.pass(1);
            REQUIRE(bench.raised().empty());

            // it failed for a moment only
            bench.report(Store::kMachine, "Low", 4);
            bench.pass(5);
            bench.report(Store::kMachine, "Low", 40);
            bench.pass(20);
            REQUIRE(bench.raised().empty());

            // failed, then nobody knows: it does not count on
            bench.report(Store::kMachine, "Low", 4);
            bench.pass(2);
            REQUIRE(bench.s.reports->store(Json(Json::Array
            {
                AlertsBench::telemetry(Store::kMachine, "Low",
                                       Json().set("cpu.percent", 1))
            }),
                                           bench.now) == 1);
            bench.desk->heard(Store::kMachine, bench.now);
            bench.pass(20);
            REQUIRE(bench.raised().empty());

            bench.report(Store::kMachine, "Low", 4);
            bench.pass(1);
            UPDRAFT_COMPARE(bench.raised().size(), std::size_t(1));

            std::string why;

            REQUIRE(
                ExceptionStore(*bench.s.db)
                    .save({ "disk", Store::kMachine, "allowed", "2027-01-24", "alice", "2026-12-21T12:00:00Z" }, &why));
            bench.desk->lookAgain();
            bench.pass(1);
            REQUIRE(bench.raised().empty());
            UPDRAFT_COMPARE(bench.s.count("SELECT COUNT(*) FROM alerts WHERE ended <> '' AND mail < 2", {}),
                            std::int64_t(0)); // nobody is told of it
        }
    }

    void aDeletedRuleOrMachineEndsIt()
    {
        AlertsBench bench;

        bench.set.rules =
        {
            {
                "disk",
                0
            }
        };

        bench.apply();
        bench.report(Store::kMachine, "Low", 4);
        bench.pass(1);
        UPDRAFT_COMPARE(bench.raised().size(), std::size_t(1));

        std::string why;

        REQUIRE(bench.s.machines->setRules(Json(Json::Array{}), &why));
        bench.pass(1);
        REQUIRE(bench.raised().empty());
        REQUIRE(bench.s.machines->setRules(AlertsBench::diskRule()["rules"], &why));
        bench.desk->lookAgain();
        bench.pass(1);
        UPDRAFT_COMPARE(bench.raised().size(), std::size_t(1));
        REQUIRE(ForgottenMachines(*bench.s.db).forget(Store::kMachine, bench.now));
        bench.desk->forget(Store::kMachine);
        bench.pass(1);
        UPDRAFT_COMPARE(bench.s.count("SELECT COUNT(*) FROM alerts WHERE machine = ?", { Store::kMachine }),
                        std::int64_t(0));
        REQUIRE(bench.raised().empty());
    }

    void silenceIsNoticedBySlowAndFastMachines()
    {
        AlertsBench bench;
        bench.set.contact = { true, 10, "" };

        bench.apply();
        bench.report(Store::kMachine, "Fast", 40, 60);
        bench.report(Store::kOther, "Slow", 40, 60);
        bench.line = { Store::kMachine };
        bench.pass(5);
        bench.line.clear();
        bench.pass(9);
        REQUIRE(bench.raised().empty());
        bench.pass(2);
        UPDRAFT_COMPARE(bench.raised().size(), std::size_t(1)); // ten minutes without its line
        UPDRAFT_COMPARE(bench.raised()[0].machine, Store::kMachine);
        bench.pass(160);
        UPDRAFT_COMPARE(bench.raised().size(), std::size_t(1));
        bench.pass(10);
        UPDRAFT_COMPARE(bench.raised().size(), std::size_t(2)); // three checks of an hour
        bench.line = { Store::kMachine };
        bench.report(Store::kOther, "Slow", 40, 60);
        bench.pass(1);
        REQUIRE(bench.raised().empty());
    }

    // A server that was off heard of nobody, and that is not the machines' fault; but what was open stays open.
    void aRestartRaisesNothingByItself()
    {
        AlertsBench bench;
        bench.set.contact = { true, 10, "" };

        bench.apply();
        bench.report(Store::kMachine, "Fast", 40, 60);
        bench.report(Store::kOther, "Gone", 40, 60);
        bench.line = { Store::kMachine, Store::kOther };
        bench.pass(3);
        bench.line = { Store::kMachine };
        bench.pass(15);
        UPDRAFT_COMPARE(bench.raised().size(), std::size_t(1));
        bench.line.clear();
        bench.now += std::chrono::hours(48);
        bench.start();
        bench.pass(3);
        UPDRAFT_COMPARE(bench.raised().size(), std::size_t(1));
        bench.line = { Store::kMachine };
        bench.pass(30);
        UPDRAFT_COMPARE(bench.raised().size(), std::size_t(1));
        UPDRAFT_COMPARE(bench.raised()[0].machine, Store::kOther);
    }

    void onlyTaggedMachinesAreMissed()
    {
        AlertsBench bench;
        bench.set.contact = { true, 10, "server" };

        bench.apply();
        bench.report(Store::kMachine, "Laptop", 40, 5);
        bench.report(Store::kOther, "Server", 40, 5);

        std::string why;
        const auto tags = MachineAbout::Change::parse(Json().set("tags", Json::Array{ "server" }), &why);

        REQUIRE(MachineAbout(*bench.s.db).change({ Store::kOther }, *tags, {}, "alice", bench.now, &why));
        bench.pass(20);
        UPDRAFT_COMPARE(bench.raised().size(), std::size_t(1));
        UPDRAFT_COMPARE(bench.raised()[0].machine, Store::kOther);
    }

    // One mail for all that is new, another when it is over, and none in between.
    void oneMailForAllThatIsNew()
    {
        AlertsBench bench;

        bench.set.rules =
        {
            {
                "disk",
                0
            }
        };

        bench.mailOn();
        bench.apply();
        bench.report(Store::kMachine, "Low\xc3\xbc", 4);
        bench.report(Store::kOther, "Lower", 2);
        bench.passAndSend(1);
        UPDRAFT_COMPARE(bench.sink.mails().size(), std::size_t(1));
        UPDRAFT_COMPARE(bench.sink.mails()[0].subject(), std::string("Updraft: 2 new alerts"));

        const std::string text = bench.sink.mails()[0].text();

        REQUIRE_MESSAGE((Text::contains(text, "Low\xc3\xbc: Room on the disk") &&
                         Text::contains(text, "Lower: Room on the disk") && Text::contains(text, "Open now: 2")),
                        text.c_str());
        bench.passAndSend(10);
        UPDRAFT_COMPARE(bench.sink.mails().size(), std::size_t(1));
        bench.report(Store::kOther, "Lower", 200);
        bench.passAndSend(1);
        UPDRAFT_COMPARE(bench.sink.mails().size(), std::size_t(2));
        UPDRAFT_COMPARE(bench.sink.mails()[1].subject(), std::string("Updraft: Over: Lower: Room on the disk"));

        // a machine that comes and goes makes one mail in five minutes, not five
        const std::size_t before = bench.sink.mails().size();

        for (int i = 0; i < 4; ++i)
        {
            bench.report(Store::kOther, "Lower", i % 2 ? 200 : 2);
            bench.passAndSend(1);
        }

        REQUIRE(bench.sink.mails().size() <= before + 1);
    }

    void aMailServerThatIsGoneLosesNothing()
    {
        AlertsBench bench;

        bench.set.rules =
        {
            {
                "disk",
                0
            }
        };

        bench.mailOn();
        bench.apply();
        bench.sink.set(MailSink::Mood::RefusesReceivers);
        bench.report(Store::kMachine, "Low", 4);
        bench.passAndSend(1);
        REQUIRE(bench.sink.mails().empty());
        UPDRAFT_COMPARE(bench.s.count("SELECT COUNT(*) FROM server_audit WHERE event = 'alerts-not-sent'", {}),
                        std::int64_t(1));
        bench.passAndSend(3);
        bench.passAndSend(5);
        UPDRAFT_COMPARE(bench.s.count("SELECT COUNT(*) FROM server_audit WHERE event = 'alerts-not-sent'", {}),
                        std::int64_t(1)); // once, not at each try
        bench.sink.set(MailSink::Mood::Takes);
        bench.desk.reset();
        bench.start(); // what waits survives a restart
        bench.passAndSend(2);
        UPDRAFT_COMPARE(bench.sink.mails().size(), std::size_t(1));
        UPDRAFT_COMPARE(bench.sink.mails()[0].subject(), std::string("Updraft: Low: Room on the disk"));
    }

    void quietTimesHoldAndThenTellAll()
    {
        AlertsBench bench;

        bench.set.rules =
        {
            {
                "disk",
                0
            }
        };

        bench.mailOn();

        const auto clock = [&](int ahead)
        {
            const auto utc = base::LocalTime::fromUtc(bench.now + minutes(ahead));
            char out[8];

            std::snprintf(out, sizeof out, "%02d:%02d", utc.hour, utc.minute);
            return std::string(out);
        };

        bench.set.quiet = { true, clock(0), clock(60) };
        bench.apply();
        bench.report(Store::kMachine, "Low", 4);
        bench.report(Store::kOther, "Short", 4);
        bench.passAndSend(20);
        bench.report(Store::kOther, "Short", 40);
        bench.passAndSend(20);
        REQUIRE(bench.sink.mails().empty());
        UPDRAFT_COMPARE(bench.raised().size(), std::size_t(1));
        bench.passAndSend(20);
        UPDRAFT_COMPARE(bench.sink.mails().size(), std::size_t(1));
        UPDRAFT_COMPARE(bench.sink.mails()[0].subject(), std::string("Updraft: 1 new alert, 1 over"));
    }

    void silencedMachinesAreRaisedButNotTold()
    {
        AlertsBench bench;

        bench.set.rules =
        {
            {
                "disk",
                0
            }
        };

        bench.mailOn();
        bench.apply();
        REQUIRE(AlertStore(*bench.s.db)
                    .silence({ Store::kMachine, "", base::Time::toIso(bench.now + minutes(30)), "oscar" }));
        REQUIRE(AlertStore(*bench.s.db)
                    .silence({ Store::kOther, "", base::Time::toIso(bench.now + minutes(30)), "oscar" }));
        bench.report(Store::kMachine, "Low", 4);
        bench.report(Store::kOther, "Short", 4);
        bench.passAndSend(10);
        UPDRAFT_COMPARE(bench.raised().size(), std::size_t(2));
        bench.report(Store::kOther, "Short", 40);
        bench.passAndSend(10);
        REQUIRE(bench.sink.mails().empty());
        bench.passAndSend(12);
        UPDRAFT_COMPARE(bench.sink.mails().size(), std::size_t(1));
        UPDRAFT_COMPARE(bench.sink.mails()[0].subject(),
                        std::string("Updraft: Low: Room on the disk")); // the other was over before
    }

    void nothingOldIsToldWhenMailIsSwitchedOn()
    {
        AlertsBench bench;

        bench.set.rules =
        {
            {
                "disk",
                0
            }
        };

        bench.apply();
        bench.report(Store::kMachine, "Low", 4);
        bench.report(Store::kOther, "Short", 4);
        bench.pass(2);
        bench.report(Store::kOther, "Short", 40);
        bench.pass(2);
        bench.mailOn();
        bench.apply();
        bench.passAndSend(1);
        UPDRAFT_COMPARE(bench.sink.mails().size(), std::size_t(1));
        UPDRAFT_COMPARE(bench.sink.mails()[0].subject(), std::string("Updraft: Low: Room on the disk"));
    }

    // Who may do what, through the real server.
    // A machine that refuses the trust file is told at once, one that is behind after a day in which it was heard from.
    void whoDoesNotGetTheTrustFile()
    {
        const test::TempDir dir;
        test::TestFleet fleet;

        const auto publish = [&]
        {
            REQUIRE((base::Fs::writeFileAtomic(dir.filePath("trust.json"), fleet.json()) &&
                     base::Fs::writeFileAtomic(dir.filePath("trust.json.sig"), fleet.sig())));
        };

        fleet.file.serial = 7;
        publish();

        UpdateFolder::Options options;
        options.folder = dir.path();
        UpdateFolder updates;
        std::string why;

        REQUIRE_MESSAGE(updates.start(options, {}, &why), why);

        const Store store("sqlite::memory:");

        REQUIRE(TrustWatch::createTables(*store.db));

        const auto says = [&](const std::string& m, std::int64_t serial, base::TimePoint at, const char* problem = "")
        {
            Json json =
                Json().set("type", "trust").set("machine", m).set("root", std::string(64, 'a')).set("serial", serial);

            if (*problem)
            {
                json.set("problem", problem);
            }

            REQUIRE(store.reports->store(Json(Json::Array{ json }), at) == 1);
        };

        TrustWatch watch(*store.db, updates);

        const auto keys = [&](base::TimePoint now)
        {
            std::string all;

            for (const auto& e : watch.events(now))
            {
                all += e.key + "@" + e.machine.substr(0, 4) + " ";
            }

            return all;
        };

        const std::string one = Store::kMachine;
        const std::string two = Store::kOther;
        const std::string behind = "trust:behind@" + one.substr(0, 4) + " ";

        says(one, 6, store.now);
        says(two, 7, store.now);
        UPDRAFT_COMPARE(keys(store.now), std::string());                          // it had no time yet
        UPDRAFT_COMPARE(keys(store.now + std::chrono::hours(48)), std::string()); // it is off: nobody knows
        says(one, 6, store.now + std::chrono::hours(25));
        UPDRAFT_COMPARE(keys(store.now + std::chrono::hours(25)), behind);
        UPDRAFT_COMPARE(TrustWatch(*store.db, updates).events(store.now + std::chrono::hours(26)).size(),
                        std::size_t(1)); // a server that started again knows since when
        says(one, 7, store.now + std::chrono::hours(26));
        UPDRAFT_COMPARE(keys(store.now + std::chrono::hours(26)), std::string());
        says(two, 7, store.now + std::chrono::hours(26), "refused");
        UPDRAFT_COMPARE(keys(store.now + std::chrono::hours(26)), "trust:refused@" + two.substr(0, 4) + " ");
        fleet.file.serial = 8;
        publish();
        says(two, 7, store.now + std::chrono::hours(27));
        UPDRAFT_COMPARE(keys(store.now + std::chrono::hours(27)), std::string()); // a new file, a new day
    }

    void reachCountsEveryMachine()
    {
        const auto one = [](const char* id, const char* label, Json trust)
        {
            Json json = Json().set("id", id).set("label", label);

            if (!trust.isNull())
            {
                json.set("trust", std::move(trust));
            }

            return json;
        };

        const auto currentOne = [](std::int64_t serial, const char* problem = "")
        {
            return Json().set("serial", serial).set("problem", problem);
        };

        const auto reach = fleet::TrustReach::of(
            Json(Json::Array
            {
                one("a", "A", currentOne(12)), one("b", "B", currentOne(11)), one("c", "C", {}),
                one("d", "D", currentOne(9)), one("e", "E", currentOne(11, "refused"))
            }),
            12);

        REQUIRE((reach.all == 5 && reach.have == 1 && reach.silent == 1 && reach.late.size() == 3));
        UPDRAFT_COMPARE(reach.text(), std::string("3 of 5 machines are behind"));
        UPDRAFT_COMPARE(reach.late[0].name + " " + reach.late[0].text(), std::string("E refuses a newer one than 11"));
        UPDRAFT_COMPARE(reach.late[1].name + " " + reach.late[1].text(), std::string("D has 9"));
        UPDRAFT_COMPARE(fleet::TrustReach::of(Json(Json::Array{ one("a", "A", {}) }), 1).text(),
                        std::string("No machine says which it has"));
        UPDRAFT_COMPARE(
            fleet::TrustReach::of(Json(Json::Array{ one("a", "A", currentOne(1)), one("b", "B", {}) }), 1).text(),
            std::string("1 machine of 2 has it, the others don't say"));
    }

    void theApi()
    {
        test::TempDir dir;
        test::AccountsServer server(dir.filePath("fleet.sqlite"));

        server.start();
        server.add("alice", accounts::Role::Admin);
        server.add("oscar", accounts::Role::Operator);
        server.add("vera", accounts::Role::Viewer);

        const std::string alice = server.token("alice");
        const std::string oscar = server.token("oscar");
        const std::string vera = server.token("vera");

        UPDRAFT_COMPARE(server.call("GET", "/admin/alerts", vera).status, 200);
        UPDRAFT_COMPARE(
            server.call("POST", "/admin/alerts/acknowledge", vera, Json().set("alerts", Json::Array{ 1 })).status, 403);
        UPDRAFT_COMPARE(
            server.call("POST", "/admin/alerts/silence", vera, Json().set("tag", "lab").set("until", "")).status, 403);
        UPDRAFT_COMPARE(server.call("GET", "/admin/alerts/settings", oscar).status, 403);
        UPDRAFT_COMPARE(server.call("POST", "/admin/alerts/test", oscar, Json()).status, 403);

        MailSink sink;
        AlertSettings want;

        want.rules =
        {
            {
                "disk",
                0
            }
        };

        want.mail =
        {
            true,
            "127.0.0.1",
            sink.port(),
            "none",
            "",
            "",
            false,
            "u@example.com",
            {
                "a@example.com"
            }
        };

        const auto tried = server.call("POST", "/admin/alerts/test", alice,
                                       Json().set("by", "mail").set("settings", want.toJson(true)));

        REQUIRE_MESSAGE(tried.status == 200, tried.text.c_str());
        UPDRAFT_COMPARE(sink.mails()[0].subject(), std::string("Updraft: Test"));
        sink.set(MailSink::Mood::RefusesReceivers);

        const auto refused = server.call("POST", "/admin/alerts/test", alice,
                                         Json().set("by", "mail").set("settings", want.toJson(true)));

        REQUIRE_MESSAGE((refused.status == 502 && Text::contains(refused.text, "550")), refused.text.c_str());

        want.mail.user = "ann";
        UPDRAFT_COMPARE(server.call("PUT", "/admin/alerts/settings", alice, want.toJson(true)).status,
                        400); // no password
        want.mail.password = "SECRET-PASSWORD";

        const auto saved = server.call("PUT", "/admin/alerts/settings", alice, want.toJson(true));

        REQUIRE_MESSAGE(saved.status == 200, saved.text.c_str());

        const auto shown = server.call("GET", "/admin/alerts/settings", alice);

        REQUIRE((shown.body["settings"]["mail"]["password_set"].asBool() &&
                 !Text::contains(shown.text + saved.text, "SECRET")));
        REQUIRE(!Text::contains(server.call("GET", "/admin/audit", alice).text, "SECRET"));

        UPDRAFT_COMPARE(
            server
                .call(
                    "POST", "/admin/alerts/silence", oscar,
                    Json().set("tag", "lab").set("until", base::Time::toIso(base::Time::now() + std::chrono::hours(2))))
                .status,
            200);
        UPDRAFT_COMPARE(server.call("GET", "/admin/alerts", vera).body["silences"][0]["tag"].asString(),
                        std::string("lab"));

        for (const Json& bad :
        {
            Json().set("tag", "lab").set("until", "2020-01-01T00:00:00Z"),
            Json().set("tag", "lab").set("until", "2099-01-01T00:00:00Z"), Json().set("until", ""),
            Json().set("machine", Store::kMachine).set("tag", "lab").set("until", "")
        })
        {
            UPDRAFT_COMPARE(server.call("POST", "/admin/alerts/silence", oscar, bad).status, 400);
        }

        UPDRAFT_COMPARE(
            server.call("POST", "/admin/alerts/silence", oscar, Json().set("machine", Store::kMachine).set("until", ""))
                .status,
            404);
        UPDRAFT_COMPARE(
            server.call("POST", "/admin/alerts/silence", oscar, Json().set("tag", "lab").set("until", "")).status, 200);
        UPDRAFT_COMPARE(server.call("GET", "/admin/alerts", vera).body["silences"].size(), std::size_t(0));

        const auto ctl = [&](std::vector<std::string> args)
        {
            args.insert(args.begin(),
            {
                "fleet", "alerts", "--server", server.base(), "--token-file", ::updraft::test::tokenFile(oscar)
            });

            test::Process process;

            process.start(UPDRAFTCTL_EXE, args);
            REQUIRE(process.waitForFinished(60000));
            return std::pair(process.exitCode(), process.readAllStandardOutput() + process.readAllStandardError());
        };

        UPDRAFT_COMPARE(ctl({}).second, std::string("no open alerts\n"));
        UPDRAFT_COMPARE(server.call("PUT", "/admin/rules", alice, AlertsBench::diskRule()).status, 200);
        UPDRAFT_COMPARE(server
                            .call("POST", "/v1/report", "",
                                  Json().set("reports", Json::Array
                                  {
                                      AlertsBench::telemetry(
                                      Store::kMachine, "Low", Json().set("disk.free_gb", 4))
                                  }))
                            .status,
                        200);

        const auto tickAlerts = [&]
        {
            server.server().alerts().tick(base::Time::now());
        };

        server.server().exclusively(tickAlerts);

        const auto listed = ctl({});

        REQUIRE_MESSAGE((listed.first == 0 && Text::contains(listed.second, "Low: Room on the disk")),
                        listed.second.c_str());
        UPDRAFT_COMPARE(ctl({ "--acknowledge", "x" }).first, 2);
        UPDRAFT_COMPARE(ctl({ "--acknowledge-all" }).second, std::string("acknowledged 1 of 1\n"));
        REQUIRE(Text::contains(ctl({}).second, "seen by oscar"));
        UPDRAFT_COMPARE(server.call("POST", "/admin/alerts/acknowledge", oscar, Json().set("alerts", Json::Array{ 99 }))
                            .body["acknowledged"]
                            .asInt(),
                        std::int64_t(0));
    }
};

UPDRAFT_CASE(TstAlerts, settingsAreReadWholeAndKeepTheirSecrets)
UPDRAFT_CASE(TstAlerts, problemsAreSaidAtTheirField)
UPDRAFT_CASE(TstAlerts, aRuleRaisesAndEnds)
UPDRAFT_CASE(TstAlerts, aDeletedRuleOrMachineEndsIt)
UPDRAFT_CASE(TstAlerts, silenceIsNoticedBySlowAndFastMachines)
UPDRAFT_CASE(TstAlerts, aRestartRaisesNothingByItself)
UPDRAFT_CASE(TstAlerts, onlyTaggedMachinesAreMissed)
UPDRAFT_CASE(TstAlerts, oneMailForAllThatIsNew)
UPDRAFT_CASE(TstAlerts, aMailServerThatIsGoneLosesNothing)
UPDRAFT_CASE(TstAlerts, quietTimesHoldAndThenTellAll)
UPDRAFT_CASE(TstAlerts, silencedMachinesAreRaisedButNotTold)
UPDRAFT_CASE(TstAlerts, nothingOldIsToldWhenMailIsSwitchedOn)
UPDRAFT_CASE(TstAlerts, whoDoesNotGetTheTrustFile)
UPDRAFT_CASE(TstAlerts, reachCountsEveryMachine)
UPDRAFT_CASE(TstAlerts, theApi)
