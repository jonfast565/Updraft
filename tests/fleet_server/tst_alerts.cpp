// Alerts: when the server raises one and when it ends, who hears of it and when, and that a mail server that is gone neither loses one nor
// holds anything up. The clock is the suite's; the mail server is on this computer.
#include "TestUtil.h"
#include "AlertDesk.h"
#include "../accounts/AccountsServer.h"
#include "ExceptionStore.h"
#include "FleetServer.h"
#include "ForgottenMachines.h"
#include "MachineAbout.h"
#include "StoreFixture.h"
#include "TrustWatch.h"

#include "updraft/base/LocalTime.h"
#include "updraft/base/Text.h"
#include "updraft/fleet/RuleLanguage.h"
#include "updraft/fleet/TrustReach.h"

#include "ChildProcess.h"
#include "Fetch.h"
#include "Files.h"
#include "MailSink.h"
#include "TestFleet.h"
#include "TestMachines.h"
#include "Utility.h"

#include <set>

using namespace updraft;
using base::Json;
using base::Text;
using fleet::AlertSettings;
using test::MailSink;
using test::Store;
using std::chrono::minutes;

namespace
{

Json telemetry(const std::string& machine, const std::string& label, Json facts, int interval = 60)
{
    return Json()
        .set("type", "telemetry")
        .set("machine", machine)
        .set("platform", "macos-arm64")
        .set("agent", "1.0.0")
        .set("label", label)
        .set("check_interval_minutes", interval)
        .set("facts", std::move(facts));
}

Json diskRule()
{
    return Json().set("rules", Json::Array
    {
        Json()
            .set("id", "disk")
            .set("title", "Room on the disk")
            .set("fact", "disk.free_gb")
            .set("op", "ge")
            .set("value", 10)
    });
}

// A desk on a store whose clock the suite moves, a minute at a time as the server does.
struct Bench
{
    Store s;
    std::set<std::string> line;
    std::unique_ptr<AlertDesk> desk;
    base::TimePoint now;
    int changes = 0;
    MailSink sink;
    AlertSettings set;

    explicit Bench(const std::string& url = "sqlite::memory:")
        : s(url),
          now(s.now)
    {
        std::string why;
        REQUIRE(s.machines->setRules(diskRule()["rules"], &why));
        start();
    }

    void start()
    {
        AlertSender::Options quick;
        quick.timeout = std::chrono::milliseconds(3000);
        desk = std::make_unique<AlertDesk>(*s.db, *s.machines, *s.audit,
                                           AlertDesk::Around
                                           {
                                               [this](const std::string& m)
                                               {
                                                   return line.contains(m);
                                               },
                                               [this]
                                               {
                                                   ++changes;
                                               },
                                               quick
                                           });
        REQUIRE(desk->open(now));
    }

    void mailOn()
    {
        set.mail.on = true;
        set.mail.server = "127.0.0.1";
        set.mail.port = sink.port();
        set.mail.security = "none";
        set.mail.from = "updraft@example.com";
        set.mail.to = { "ann@example.com" };
    }

    void apply()
    {
        REQUIRE_MESSAGE(set.problem().empty(), set.problem().c_str());
        REQUIRE(AlertStore(*s.db).save(set, "alice", now));
        desk.reset();
        start();
    }

    void report(const std::string& machine, const std::string& label, double freeGb, int interval = 60)
    {
        REQUIRE(s.reports->store(
                    Json(Json::Array{ telemetry(machine, label, Json().set("disk.free_gb", freeGb), interval) }),
                    now) == 1);
        desk->heard(machine, now);
    }

    void pass(int howMany)
    {
        for (int i = 0; i < howMany; ++i)
        {
            now += minutes(1);
            desk->tick(now);
        }
    }

    // A minute, and then as many moments as the message on its way needs.
    void passAndSend(int howMany)
    {
        pass(howMany);
        std::this_thread::sleep_for(std::chrono::milliseconds(150));
        pass(1);
    }

    std::vector<AlertStore::Alert> raised() const
    {
        auto all = AlertStore(*s.db).open();
        std::erase_if(all,
                      [](const AlertStore::Alert& a)
                      {
                          return a.raised.empty();
                      });
        return all;
    }
};

} // namespace

class TstAlerts
{
public:
    void settingsAreReadWholeAndKeepTheirSecrets()
    {
        AlertSettings s;
        s.contact = { true, 20, "server" };

        s.rules =
        {
            {
                "disk",
                15
            }
        };

        s.quiet = { true, "22:00", "07:00" };

        s.mail =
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

        s.webhook = { true, "https://hook.example.com/x", "0123456789abcdef", false };
        REQUIRE_MESSAGE(s.problem().empty(), s.problem().c_str());
        std::string why;
        REQUIRE(AlertSettings::read(s.toJson(true), &why) == s);
        const std::string shown = s.toJson(false).dump();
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
            AlertSettings next = *AlertSettings::read(s.toJson(false), &why);
            change(next);
            next.keepSecrets(s);
            return next;
        };

        UPDRAFT_COMPARE(again([](AlertSettings&) {}).mail.password, std::string("PASSWORD-1"));
        UPDRAFT_COMPARE(again([](AlertSettings&) {}).webhook.secret, std::string("0123456789abcdef"));

        for (const auto& change : std::vector<std::function<void(AlertSettings&)>>
        {
            [](AlertSettings& n)
            {
                n.mail.server =
                    "mail.elsewhere.example";
            },
            [](AlertSettings& n)
            {
                n.mail.port = 25;
            },
            [](AlertSettings& n)
            {
                n.mail.user = "bo";
            },
            [](AlertSettings& n)
            {
                n.mail.security = "tls";
            }
        })
        {
            const AlertSettings next = again(change);
            REQUIRE(next.mail.password.empty());
            REQUIRE(Text::contains(next.problem(), "password"));
        }
    }

    void problemsAreSaidAtTheirField()
    {
        using F = AlertSettings::Field;
        AlertSettings s;
        UPDRAFT_COMPARE(s.problem(), std::string()); // nothing on, nothing wrong
        s.contact = { true, 1, "Not a tag" };
        s.quiet = { true, "7:00", "24:00" };
        s.mail.on = s.webhook.on = true;
        s.mail.security = "none";
        s.mail.server = "smtp.example.com";
        s.mail.user = "ann";
        s.webhook.url = "http://example.com/";

        for (const F f :
        {
            F::ContactMinutes, F::ContactTag, F::QuietFrom, F::QuietTo, F::MailSecurity, F::MailPassword, F::MailFrom,
            F::MailTo, F::WebhookUrl, F::WebhookSecret
        })
        {
            REQUIRE_MESSAGE(!s.problem(f).empty(), int(f));
        }

        s.quiet = { true, "22:00", "07:00" };

        for (const auto& [at, quiet] : std::vector<std::pair<int, bool>>
        {
            { 21 * 60 + 59, false },
            { 22 * 60, true },
            { 0, true },
            { 6 * 60 + 59, true },
            { 7 * 60, false }
        })
        {
            UPDRAFT_COMPARE(s.quietAt(at), quiet);
        }

        s.quiet = { true, "12:00", "13:00" };
        REQUIRE((s.quietAt(12 * 60 + 30) && !s.quietAt(13 * 60) && !s.quietAt(3 * 60)));
    }

    // Unknown neither raises nor ends; a pass does; what a person changed ends it silently.
    void aRuleRaisesAndEnds()
    {
        for (const std::string& url : Store::urls())
        {
            Bench b(url);

            b.set.rules =
            {
                {
                    "disk",
                    10
                }
            };

            b.apply();
            b.report(Store::kMachine, "Low", 4);
            b.report(Store::kOther, "Roomy", 400);
            b.pass(1);
            REQUIRE(b.raised().empty()); // not long enough
            b.pass(10);
            UPDRAFT_COMPARE(b.raised().size(), std::size_t(1));
            UPDRAFT_COMPARE(b.raised()[0].machine, Store::kMachine);
            REQUIRE(Text::contains(b.raised()[0].evidence, "4"));
            REQUIRE(
                b.s.reports->store(Json(Json::Array{ telemetry(Store::kMachine, "Low", Json().set("cpu.percent", 1)) }),
                                   b.now) == 1); // no word of the disk
            b.desk->heard(Store::kMachine, b.now);
            b.pass(1);
            UPDRAFT_COMPARE(b.raised().size(), std::size_t(1));
            b.report(Store::kMachine, "Low", 40);
            b.pass(1);
            REQUIRE(b.raised().empty());

            // it failed for a moment only
            b.report(Store::kMachine, "Low", 4);
            b.pass(5);
            b.report(Store::kMachine, "Low", 40);
            b.pass(20);
            REQUIRE(b.raised().empty());

            // failed, then nobody knows: it does not count on
            b.report(Store::kMachine, "Low", 4);
            b.pass(2);
            REQUIRE(
                b.s.reports->store(Json(Json::Array{ telemetry(Store::kMachine, "Low", Json().set("cpu.percent", 1)) }),
                                   b.now) == 1);
            b.desk->heard(Store::kMachine, b.now);
            b.pass(20);
            REQUIRE(b.raised().empty());

            b.report(Store::kMachine, "Low", 4);
            b.pass(1);
            UPDRAFT_COMPARE(b.raised().size(), std::size_t(1));
            std::string why;
            REQUIRE(ExceptionStore(*b.s.db).save(
                { "disk", Store::kMachine, "allowed", "2027-01-24", "alice", "2026-12-21T12:00:00Z" }, &why));
            b.desk->lookAgain();
            b.pass(1);
            REQUIRE(b.raised().empty());
            UPDRAFT_COMPARE(b.s.count("SELECT COUNT(*) FROM alerts WHERE ended <> '' AND mail < 2", {}),
                            std::int64_t(0)); // nobody is told of it
        }
    }

    void aDeletedRuleOrMachineEndsIt()
    {
        Bench b;

        b.set.rules =
        {
            {
                "disk",
                0
            }
        };

        b.apply();
        b.report(Store::kMachine, "Low", 4);
        b.pass(1);
        UPDRAFT_COMPARE(b.raised().size(), std::size_t(1));
        std::string why;
        REQUIRE(b.s.machines->setRules(Json(Json::Array{}), &why));
        b.pass(1);
        REQUIRE(b.raised().empty());
        REQUIRE(b.s.machines->setRules(diskRule()["rules"], &why));
        b.desk->lookAgain();
        b.pass(1);
        UPDRAFT_COMPARE(b.raised().size(), std::size_t(1));
        REQUIRE(ForgottenMachines(*b.s.db).forget(Store::kMachine, b.now));
        b.desk->forget(Store::kMachine);
        b.pass(1);
        UPDRAFT_COMPARE(b.s.count("SELECT COUNT(*) FROM alerts WHERE machine = ?", { Store::kMachine }),
                        std::int64_t(0));
        REQUIRE(b.raised().empty());
    }

    void silenceIsNoticedBySlowAndFastMachines()
    {
        Bench b;
        b.set.contact = { true, 10, "" };
        b.apply();
        b.report(Store::kMachine, "Fast", 40, 60);
        b.report(Store::kOther, "Slow", 40, 60);
        b.line = { Store::kMachine };
        b.pass(5);
        b.line.clear();
        b.pass(9);
        REQUIRE(b.raised().empty());
        b.pass(2);
        UPDRAFT_COMPARE(b.raised().size(), std::size_t(1)); // ten minutes without its line
        UPDRAFT_COMPARE(b.raised()[0].machine, Store::kMachine);
        b.pass(160);
        UPDRAFT_COMPARE(b.raised().size(), std::size_t(1));
        b.pass(10);
        UPDRAFT_COMPARE(b.raised().size(), std::size_t(2)); // three checks of an hour
        b.line = { Store::kMachine };
        b.report(Store::kOther, "Slow", 40, 60);
        b.pass(1);
        REQUIRE(b.raised().empty());
    }

    // A server that was off heard of nobody, and that is not the machines' fault; but what was open stays open.
    void aRestartRaisesNothingByItself()
    {
        Bench b;
        b.set.contact = { true, 10, "" };
        b.apply();
        b.report(Store::kMachine, "Fast", 40, 60);
        b.report(Store::kOther, "Gone", 40, 60);
        b.line = { Store::kMachine, Store::kOther };
        b.pass(3);
        b.line = { Store::kMachine };
        b.pass(15);
        UPDRAFT_COMPARE(b.raised().size(), std::size_t(1));
        b.line.clear();
        b.now += std::chrono::hours(48);
        b.start();
        b.pass(3);
        UPDRAFT_COMPARE(b.raised().size(), std::size_t(1));
        b.line = { Store::kMachine };
        b.pass(30);
        UPDRAFT_COMPARE(b.raised().size(), std::size_t(1));
        UPDRAFT_COMPARE(b.raised()[0].machine, Store::kOther);
    }

    void onlyTaggedMachinesAreMissed()
    {
        Bench b;
        b.set.contact = { true, 10, "server" };
        b.apply();
        b.report(Store::kMachine, "Laptop", 40, 5);
        b.report(Store::kOther, "Server", 40, 5);
        std::string why;
        const auto tags = MachineAbout::Change::parse(Json().set("tags", Json::Array{ "server" }), &why);
        REQUIRE(MachineAbout(*b.s.db).change({ Store::kOther }, *tags, {}, "alice", b.now, &why));
        b.pass(20);
        UPDRAFT_COMPARE(b.raised().size(), std::size_t(1));
        UPDRAFT_COMPARE(b.raised()[0].machine, Store::kOther);
    }

    // One mail for all that is new, another when it is over, and none in between.
    void oneMailForAllThatIsNew()
    {
        Bench b;

        b.set.rules =
        {
            {
                "disk",
                0
            }
        };

        b.mailOn();
        b.apply();
        b.report(Store::kMachine, "Low\xc3\xbc", 4);
        b.report(Store::kOther, "Lower", 2);
        b.passAndSend(1);
        UPDRAFT_COMPARE(b.sink.mails().size(), std::size_t(1));
        UPDRAFT_COMPARE(b.sink.mails()[0].subject(), std::string("Updraft: 2 new alerts"));
        const std::string text = b.sink.mails()[0].text();
        REQUIRE_MESSAGE((Text::contains(text, "Low\xc3\xbc: Room on the disk") &&
                         Text::contains(text, "Lower: Room on the disk") && Text::contains(text, "Open now: 2")),
                        text.c_str());
        b.passAndSend(10);
        UPDRAFT_COMPARE(b.sink.mails().size(), std::size_t(1));
        b.report(Store::kOther, "Lower", 200);
        b.passAndSend(1);
        UPDRAFT_COMPARE(b.sink.mails().size(), std::size_t(2));
        UPDRAFT_COMPARE(b.sink.mails()[1].subject(), std::string("Updraft: Over: Lower: Room on the disk"));
        // a machine that comes and goes makes one mail in five minutes, not five
        const std::size_t before = b.sink.mails().size();

        for (int i = 0; i < 4; ++i)
        {
            b.report(Store::kOther, "Lower", i % 2 ? 200 : 2);
            b.passAndSend(1);
        }

        REQUIRE(b.sink.mails().size() <= before + 1);
    }

    void aMailServerThatIsGoneLosesNothing()
    {
        Bench b;

        b.set.rules =
        {
            {
                "disk",
                0
            }
        };

        b.mailOn();
        b.apply();
        b.sink.set(MailSink::Mood::RefusesReceivers);
        b.report(Store::kMachine, "Low", 4);
        b.passAndSend(1);
        REQUIRE(b.sink.mails().empty());
        UPDRAFT_COMPARE(b.s.count("SELECT COUNT(*) FROM server_audit WHERE event = 'alerts-not-sent'", {}),
                        std::int64_t(1));
        b.passAndSend(3);
        b.passAndSend(5);
        UPDRAFT_COMPARE(b.s.count("SELECT COUNT(*) FROM server_audit WHERE event = 'alerts-not-sent'", {}),
                        std::int64_t(1)); // once, not at each try
        b.sink.set(MailSink::Mood::Takes);
        b.desk.reset();
        b.start(); // what waits survives a restart
        b.passAndSend(2);
        UPDRAFT_COMPARE(b.sink.mails().size(), std::size_t(1));
        UPDRAFT_COMPARE(b.sink.mails()[0].subject(), std::string("Updraft: Low: Room on the disk"));
    }

    void quietTimesHoldAndThenTellAll()
    {
        Bench b;

        b.set.rules =
        {
            {
                "disk",
                0
            }
        };

        b.mailOn();
        const auto clock = [&](int ahead)
        {
            const auto l = base::LocalTime::fromUtc(b.now + minutes(ahead));
            char out[8];
            std::snprintf(out, sizeof out, "%02d:%02d", l.hour, l.minute);
            return std::string(out);
        };

        b.set.quiet = { true, clock(0), clock(60) };
        b.apply();
        b.report(Store::kMachine, "Low", 4);
        b.report(Store::kOther, "Short", 4);
        b.passAndSend(20);
        b.report(Store::kOther, "Short", 40);
        b.passAndSend(20);
        REQUIRE(b.sink.mails().empty());
        UPDRAFT_COMPARE(b.raised().size(), std::size_t(1));
        b.passAndSend(20);
        UPDRAFT_COMPARE(b.sink.mails().size(), std::size_t(1));
        UPDRAFT_COMPARE(b.sink.mails()[0].subject(), std::string("Updraft: 1 new alert, 1 over"));
    }

    void silencedMachinesAreRaisedButNotTold()
    {
        Bench b;

        b.set.rules =
        {
            {
                "disk",
                0
            }
        };

        b.mailOn();
        b.apply();
        REQUIRE(AlertStore(*b.s.db).silence({ Store::kMachine, "", base::Time::toIso(b.now + minutes(30)), "oscar" }));
        REQUIRE(AlertStore(*b.s.db).silence({ Store::kOther, "", base::Time::toIso(b.now + minutes(30)), "oscar" }));
        b.report(Store::kMachine, "Low", 4);
        b.report(Store::kOther, "Short", 4);
        b.passAndSend(10);
        UPDRAFT_COMPARE(b.raised().size(), std::size_t(2));
        b.report(Store::kOther, "Short", 40);
        b.passAndSend(10);
        REQUIRE(b.sink.mails().empty());
        b.passAndSend(12);
        UPDRAFT_COMPARE(b.sink.mails().size(), std::size_t(1));
        UPDRAFT_COMPARE(b.sink.mails()[0].subject(),
                        std::string("Updraft: Low: Room on the disk")); // the other was over before
    }

    void nothingOldIsToldWhenMailIsSwitchedOn()
    {
        Bench b;

        b.set.rules =
        {
            {
                "disk",
                0
            }
        };

        b.apply();
        b.report(Store::kMachine, "Low", 4);
        b.report(Store::kOther, "Short", 4);
        b.pass(2);
        b.report(Store::kOther, "Short", 40);
        b.pass(2);
        b.mailOn();
        b.apply();
        b.passAndSend(1);
        UPDRAFT_COMPARE(b.sink.mails().size(), std::size_t(1));
        UPDRAFT_COMPARE(b.sink.mails()[0].subject(), std::string("Updraft: Low: Room on the disk"));
    }

    // Who may do what, through the real server.
    // A machine that refuses the trust file is told at once, one that is behind after a day in which it was heard from.
    void whoDoesNotGetTheTrustFile()
    {
        const test::TempDir d;
        test::TestFleet fleet;
        const auto publish = [&]
        {
            REQUIRE((base::Fs::writeFileAtomic(d.filePath("trust.json"), fleet.json()) &&
                     base::Fs::writeFileAtomic(d.filePath("trust.json.sig"), fleet.sig())));
        };

        fleet.file.serial = 7;
        publish();
        UpdateFolder::Options o;
        o.folder = d.path();
        UpdateFolder updates;
        std::string why;
        REQUIRE_MESSAGE(updates.start(o, {}, &why), why);
        const Store s("sqlite::memory:");
        REQUIRE(TrustWatch::createTables(*s.db));
        const auto says = [&](const std::string& m, std::int64_t serial, base::TimePoint at, const char* problem = "")
        {
            Json t =
                Json().set("type", "trust").set("machine", m).set("root", std::string(64, 'a')).set("serial", serial);

            if (*problem)
            {
                t.set("problem", problem);
            }

            REQUIRE(s.reports->store(Json(Json::Array{ t }), at) == 1);
        };

        TrustWatch watch(*s.db, updates);
        const auto keys = [&](base::TimePoint now)
        {
            std::string all;

            for (const auto& e : watch.events(now))
            {
                all += e.key + "@" + e.machine.substr(0, 4) + " ";
            }

            return all;
        };

        const std::string one = Store::kMachine, two = Store::kOther, behind = "trust:behind@" + one.substr(0, 4) + " ";
        says(one, 6, s.now);
        says(two, 7, s.now);
        UPDRAFT_COMPARE(keys(s.now), std::string());                          // it had no time yet
        UPDRAFT_COMPARE(keys(s.now + std::chrono::hours(48)), std::string()); // it is off: nobody knows
        says(one, 6, s.now + std::chrono::hours(25));
        UPDRAFT_COMPARE(keys(s.now + std::chrono::hours(25)), behind);
        UPDRAFT_COMPARE(TrustWatch(*s.db, updates).events(s.now + std::chrono::hours(26)).size(),
                        std::size_t(1)); // a server that started again knows since when
        says(one, 7, s.now + std::chrono::hours(26));
        UPDRAFT_COMPARE(keys(s.now + std::chrono::hours(26)), std::string());
        says(two, 7, s.now + std::chrono::hours(26), "refused");
        UPDRAFT_COMPARE(keys(s.now + std::chrono::hours(26)), "trust:refused@" + two.substr(0, 4) + " ");
        fleet.file.serial = 8;
        publish();
        says(two, 7, s.now + std::chrono::hours(27));
        UPDRAFT_COMPARE(keys(s.now + std::chrono::hours(27)), std::string()); // a new file, a new day
    }

    void reachCountsEveryMachine()
    {
        const auto m = [](const char* id, const char* label, Json trust)
        {
            Json o = Json().set("id", id).set("label", label);

            if (!trust.isNull())
            {
                o.set("trust", std::move(trust));
            }

            return o;
        };

        const auto t = [](std::int64_t serial, const char* problem = "")
        {
            return Json().set("serial", serial).set("problem", problem);
        };

        const auto r = fleet::TrustReach::of(Json(Json::Array
        {
            m("a", "A", t(12)), m("b", "B", t(11)), m("c", "C", {}), m("d", "D", t(9)), m("e", "E", t(11, "refused"))
        }),
                                             12);
        REQUIRE((r.all == 5 && r.have == 1 && r.silent == 1 && r.late.size() == 3));
        UPDRAFT_COMPARE(r.text(), std::string("3 of 5 machines are behind"));
        UPDRAFT_COMPARE(r.late[0].name + " " + r.late[0].text(), std::string("E refuses a newer one than 11"));
        UPDRAFT_COMPARE(r.late[1].name + " " + r.late[1].text(), std::string("D has 9"));
        UPDRAFT_COMPARE(fleet::TrustReach::of(Json(Json::Array{ m("a", "A", {}) }), 1).text(),
                        std::string("No machine says which it has"));
        UPDRAFT_COMPARE(fleet::TrustReach::of(Json(Json::Array{ m("a", "A", t(1)), m("b", "B", {}) }), 1).text(),
                        std::string("1 machine of 2 has it, the others don't say"));
    }

    void theApi()
    {
        test::TempDir dir;
        test::AccountsServer s(dir.filePath("fleet.sqlite"));
        s.start();
        s.add("alice", accounts::Role::Admin);
        s.add("oscar", accounts::Role::Operator);
        s.add("vera", accounts::Role::Viewer);
        const std::string alice = s.token("alice"), oscar = s.token("oscar"), vera = s.token("vera");
        UPDRAFT_COMPARE(s.call("GET", "/admin/alerts", vera).status, 200);
        UPDRAFT_COMPARE(
            s.call("POST", "/admin/alerts/acknowledge", vera, Json().set("alerts", Json::Array{ 1 })).status, 403);
        UPDRAFT_COMPARE(s.call("POST", "/admin/alerts/silence", vera, Json().set("tag", "lab").set("until", "")).status,
                        403);
        UPDRAFT_COMPARE(s.call("GET", "/admin/alerts/settings", oscar).status, 403);
        UPDRAFT_COMPARE(s.call("POST", "/admin/alerts/test", oscar, Json()).status, 403);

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

        const auto tried =
            s.call("POST", "/admin/alerts/test", alice, Json().set("by", "mail").set("settings", want.toJson(true)));
        REQUIRE_MESSAGE(tried.status == 200, tried.text.c_str());
        UPDRAFT_COMPARE(sink.mails()[0].subject(), std::string("Updraft: Test"));
        sink.set(MailSink::Mood::RefusesReceivers);
        const auto refused =
            s.call("POST", "/admin/alerts/test", alice, Json().set("by", "mail").set("settings", want.toJson(true)));
        REQUIRE_MESSAGE((refused.status == 502 && Text::contains(refused.text, "550")), refused.text.c_str());

        want.mail.user = "ann";
        UPDRAFT_COMPARE(s.call("PUT", "/admin/alerts/settings", alice, want.toJson(true)).status, 400); // no password
        want.mail.password = "SECRET-PASSWORD";
        const auto saved = s.call("PUT", "/admin/alerts/settings", alice, want.toJson(true));
        REQUIRE_MESSAGE(saved.status == 200, saved.text.c_str());
        const auto shown = s.call("GET", "/admin/alerts/settings", alice);
        REQUIRE((shown.body["settings"]["mail"]["password_set"].asBool() &&
                 !Text::contains(shown.text + saved.text, "SECRET")));
        REQUIRE(!Text::contains(s.call("GET", "/admin/audit", alice).text, "SECRET"));

        UPDRAFT_COMPARE(
            s.call("POST", "/admin/alerts/silence", oscar,
                   Json().set("tag", "lab").set("until", base::Time::toIso(base::Time::now() + std::chrono::hours(2))))
                .status,
            200);
        UPDRAFT_COMPARE(s.call("GET", "/admin/alerts", vera).body["silences"][0]["tag"].asString(), std::string("lab"));

        for (const Json& bad :
        {
            Json().set("tag", "lab").set("until", "2020-01-01T00:00:00Z"),
            Json().set("tag", "lab").set("until", "2099-01-01T00:00:00Z"), Json().set("until", ""),
            Json().set("machine", Store::kMachine).set("tag", "lab").set("until", "")
        })
        {
            UPDRAFT_COMPARE(s.call("POST", "/admin/alerts/silence", oscar, bad).status, 400);
        }

        UPDRAFT_COMPARE(
            s.call("POST", "/admin/alerts/silence", oscar, Json().set("machine", Store::kMachine).set("until", ""))
                .status,
            404);
        UPDRAFT_COMPARE(
            s.call("POST", "/admin/alerts/silence", oscar, Json().set("tag", "lab").set("until", "")).status, 200);
        UPDRAFT_COMPARE(s.call("GET", "/admin/alerts", vera).body["silences"].size(), std::size_t(0));
        const auto ctl = [&](std::vector<std::string> args)
        {
            args.insert(args.begin(),
                        { "fleet", "alerts", "--server", s.base(), "--token-file", ::updraft::test::tokenFile(oscar) });
            test::Process p;
            p.start(UPDRAFTCTL_EXE, args);
            REQUIRE(p.waitForFinished(60000));
            return std::pair(p.exitCode(), p.readAllStandardOutput() + p.readAllStandardError());
        };

        UPDRAFT_COMPARE(ctl({}).second, std::string("no open alerts\n"));
        UPDRAFT_COMPARE(s.call("PUT", "/admin/rules", alice, diskRule()).status, 200);
        UPDRAFT_COMPARE(s.call("POST", "/v1/report", "",
                               Json().set("reports", Json::Array
                               {
                                   telemetry(Store::kMachine, "Low",
                                             Json().set("disk.free_gb", 4))
                               }))
                            .status,
                        200);
        s.server().exclusively(
            [&]
            {
                s.server().alerts().tick(base::Time::now());
            });
        const auto listed = ctl({});
        REQUIRE_MESSAGE((listed.first == 0 && Text::contains(listed.second, "Low: Room on the disk")),
                        listed.second.c_str());
        UPDRAFT_COMPARE(ctl({ "--acknowledge", "x" }).first, 2);
        UPDRAFT_COMPARE(ctl({ "--acknowledge-all" }).second, std::string("acknowledged 1 of 1\n"));
        REQUIRE(Text::contains(ctl({}).second, "seen by oscar"));
        UPDRAFT_COMPARE(s.call("POST", "/admin/alerts/acknowledge", oscar, Json().set("alerts", Json::Array{ 99 }))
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
