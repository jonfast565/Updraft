// What a person or the settings decide on an old computer, as on a new one: pausing, skipping, installing later,
// channels, going back, installing again, schedules and health checks.
#include "FakeMachine.h"
#include "UpdateFolder.h"
#include "updraft/base/LocalTime.h"
#include "updraft/legacy/Cli.h"
#include "updraft/legacy/Contents.h"
#include "updraft/model/StepBack.h"

using namespace updraft;
using base::Json;
using legacy::Contents;
using legacy::Engine;
using test::FakeMachine;
using test::UpdateFolder;
using Action = Contents::Action;
using End = legacy::RunResult::End;
using std::chrono::hours;

class TstLegacyChoices
{
    // One old computer. Every verb is a new start of the program, as in real life.
    struct Computer
    {
        Computer()
        {
            u.policy(1);
            u.release("1.0.0");
            settings = u.settings();
        }

        bool run(const std::vector<std::string>& args)
        {
            u.put(u.state() + "/config.jsn", settings.dump());
            legacy::Cli c(m, u.state());
            const int code = c.run(args);
            REQUIRE(code != legacy::Cli::Usage);
            view = legacy::View::fromIni(c.view().ini());
            why = c.error();
            return code == legacy::Cli::Ok;
        }

        void offer(const std::string& version, const std::function<void(Json&, Json&)>& change = {})
        {
            u.release(version, "FIX.BAT", change);
            u.policy(++serial, UpdateFolder::channel(version));
        }

        void automatic() { settings.set("install_mode", "auto"); }

        const legacy::View::Software& fix() const { return view.software.at(0); }

        std::size_t runs() const { return m.runs.size(); }

        std::string local(base::TimePoint t) const { return Engine::when(t); }

        UpdateFolder u;
        FakeMachine m;
        Json settings;
        legacy::View view;
        std::string why;
        int serial = 1;
    };

    static bool contains(const std::string& s, std::string_view part) { return s.find(part) != std::string::npos; }

    static void removable(Json& a, Json&)
    {
        a.set("installer",
              Json()
                  .set("type", "custom")
                  .set("root", "C:\\ACME")
                  .set("uninstall",
                       Json().set("program", "/opt/acme/remove").set("args", Json(Json::Array{ "/dir={root}" }))));
    }

public:
    void pausedInstallsNothingByItself()
    {
        Computer c;
        c.automatic();
        REQUIRE(c.run({ "pause" }));
        REQUIRE((c.view.paused && contains(c.view.status.text, "Paused")));
        REQUIRE(c.run({ "check" }));
        UPDRAFT_COMPARE(c.runs(), std::size_t(0));
        REQUIRE(c.run({ "install", "fix" })); // a person still may
        c.offer("1.1.0");
        REQUIRE(c.run({ "check" }));
        UPDRAFT_COMPARE(c.runs(), std::size_t(1));
        REQUIRE(c.run({ "resume" }));
        REQUIRE(!c.view.paused);
        UPDRAFT_COMPARE(c.runs(), std::size_t(2));
    }

    void aSkippedVersionIsNotOffered()
    {
        Computer c;
        c.automatic();
        c.settings.set("maintenance_window", Json().set("start", "00:00").set("end", "00:00"));
        REQUIRE(c.run({ "pause" }));
        REQUIRE(c.run({ "skip", "fix" }));
        REQUIRE(c.run({ "resume" }));
        REQUIRE((c.fix().skipped && !c.view.canUpdate));
        UPDRAFT_COMPARE(c.fix().state.text, std::string("Skipped"));
        REQUIRE(c.run({ "install-all" }));
        UPDRAFT_COMPARE(c.runs(), std::size_t(0));
        c.offer("1.1.0"); // a newer one is offered again
        REQUIRE(c.run({ "check" }));
        UPDRAFT_COMPARE(c.fix().installed, std::string("1.1.0"));
        REQUIRE(!c.run({ "skip", "fix" }));
        REQUIRE(contains(c.why, "nothing to skip"));

        Computer d;
        REQUIRE(d.run({ "skip", "fix" }));
        REQUIRE(d.run({ "unskip", "fix" }));
        UPDRAFT_COMPARE(d.fix().state.text, std::string("Ready"));
    }

    void installsAtTheChosenTime()
    {
        Computer c; // "ask": choosing a time is the yes
        const std::string at = c.local(c.m.time + hours(5));
        REQUIRE(!c.run({ "later", "fix", "window" }));
        REQUIRE(contains(c.why, "maintenance_window"));
        REQUIRE(c.run({ "later", "fix", at }));
        UPDRAFT_COMPARE(c.fix().state.text, std::string("Scheduled"));
        REQUIRE(contains(c.fix().text, at));
        c.m.time += hours(4);
        REQUIRE(c.run({ "check" }));
        UPDRAFT_COMPARE(c.runs(), std::size_t(0));
        c.m.time += hours(2);
        REQUIRE(c.run({ "check" }));
        UPDRAFT_COMPARE(c.runs(), std::size_t(1));
        UPDRAFT_COMPARE(c.fix().installed, std::string("1.0.0"));

        std::string why;
        for (const char* bad :
             { "", "tomorrow", "2026-13-01 02:00", "2026-12-20 02:00", "2036-12-20 02:00", "2026-12-23" })
        {
            REQUIRE_MESSAGE(!Engine::laterTime(bad, c.m.time, &why), bad);
        }

        const auto change = [](Json& a, Json&)
        {
            a.set("installer", Json().set("type", "custom").set("attended", true));
        };

        c.offer("1.1.0", change);
        REQUIRE(!c.run({ "later", "fix", c.local(c.m.time + hours(5)) }));
        REQUIRE(contains(c.why, "asks questions"));
    }

    // The settings' window holds back what installs by itself, never what a person starts.
    void waitsForTheWindow()
    {
        Computer c;
        c.automatic();
        const auto now = base::LocalTime::fromUtc(c.m.time);
        const auto clock = [&](int plus)
        {
            char t[8];
            std::snprintf(t, sizeof t, "%02d:00", (now.hour + plus) % 24);
            return std::string(t);
        };

        c.settings.set("maintenance_window", Json().set("start", clock(3)).set("end", clock(5)));
        REQUIRE(c.run({ "check" }));
        UPDRAFT_COMPARE(c.runs(), std::size_t(0));
        UPDRAFT_COMPARE(c.fix().state.text, std::string("Scheduled"));
        REQUIRE((c.fix().canInstall && c.fix().canWindow));
        c.m.time += hours(4);
        REQUIRE(c.run({ "check" }));
        UPDRAFT_COMPARE(c.runs(), std::size_t(1));

        Computer d; // a product's own schedule instead; "later … window" means the next time it allows
        d.settings.set(
            "products",
            Json(Json::Array
            {
                Json()
                    .set("name", "fix")
                    .set("install_schedule", Json().set("at", clock(3)).set("duration_minutes", 60))
            }));
        REQUIRE(d.run({ "later", "fix", "window" }));
        d.m.time += hours(1);
        REQUIRE(d.run({ "check" }));
        UPDRAFT_COMPARE(d.runs(), std::size_t(0));
        d.m.time += hours(2);
        REQUIRE(d.run({ "check" }));
        UPDRAFT_COMPARE(d.runs(), std::size_t(1));
    }

    void thePublisherForcesAfterAWhile()
    {
        Computer c;
        const Json stable = Json().set("version", "1.0.0").set("force_after_hours", 24);
        c.u.policy(++c.serial, Json().set("channels", Json().set("stable", stable)));
        REQUIRE(c.run({ "check" }));
        c.m.time += hours(23);
        REQUIRE(c.run({ "check" }));
        UPDRAFT_COMPARE(c.runs(), std::size_t(0));
        c.m.time += hours(2);
        REQUIRE(c.run({ "check" }));
        UPDRAFT_COMPARE(c.runs(), std::size_t(1));
    }

    void changesTheChannel()
    {
        Computer c;
        c.u.release("2.0.0");
        c.u.policy(
            ++c.serial,
            Json().set(
                "channels",
                Json().set("stable", Json().set("version", "1.0.0")).set("beta", Json().set("version", "2.0.0"))));
        REQUIRE(!c.run({ "channel", "fix", "nightly" }));
        REQUIRE(contains(c.why, "no channel \"nightly\""));
        REQUIRE(c.run({ "channel", "fix", "beta" }));
        UPDRAFT_COMPARE(c.fix().target, std::string("2.0.0"));
        REQUIRE(c.run({ "check" })); // it is remembered
        UPDRAFT_COMPARE(c.fix().channel, std::string("beta"));
    }

    void goesBackToTheVersionBefore()
    {
        Computer c;
        REQUIRE(c.run({ "install", "fix" }));
        REQUIRE(c.fix().previous.empty());
        c.offer("2.0.0", &TstLegacyChoices::removable);
        REQUIRE(c.run({ "install", "fix" }));
        UPDRAFT_COMPARE(c.fix().previous, std::string("1.0.0"));

        c.m.installedResult =
        {
            End::Exited,
            7,
            {}
        };

        REQUIRE(!c.run({ "rollback", "fix" })); // its uninstaller failed: 2.0.0 is still there
        REQUIRE(contains(c.why, "ended with code 7"));
        UPDRAFT_COMPARE(c.fix().installed, std::string("2.0.0"));

        c.m.installedResult =
        {
            End::Exited,
            0,
            {}
        };

        REQUIRE_MESSAGE(c.run({ "rollback", "fix" }), c.why);
        UPDRAFT_COMPARE(c.m.installedRuns.back().file, std::string("/opt/acme/remove"));
        REQUIRE((c.m.installedRuns.back().args == std::vector<std::string>{ "/dir=C:\\ACME" }));
        UPDRAFT_COMPARE(c.fix().installed, std::string("1.0.0"));
        REQUIRE((c.fix().skipped && c.fix().previous.empty()));
        c.automatic();
        const std::size_t before = c.runs();
        REQUIRE(c.run({ "check" })); // and does not come back by itself
        UPDRAFT_COMPARE(c.runs(), before);
    }

    // Nobody has to do anything by hand when the publisher takes a version back, even a recalled one.
    void thePublisherTakesAVersionBack()
    {
        Computer c;
        REQUIRE(c.run({ "install", "fix" }));
        c.offer("2.0.0", &TstLegacyChoices::removable);
        REQUIRE(c.run({ "install", "fix" }));
        c.u.policy(++c.serial, UpdateFolder::channel("1.0.0").set("recalled", Json(Json::Array{ "2.0.0" })));
        REQUIRE(c.run({ "check" }));
        REQUIRE(contains(c.fix().state.text, "Ready"));
        c.automatic();
        REQUIRE_MESSAGE(c.run({ "check" }), c.why);
        UPDRAFT_COMPARE(c.m.installedRuns.size(), std::size_t(1)); // the uninstaller of 2.0.0
        UPDRAFT_COMPARE(c.fix().installed, std::string("1.0.0"));
        REQUIRE(!c.fix().skipped); // it was not a person's decision
        c.u.policy(++c.serial, UpdateFolder::channel("2.0.0"));
        REQUIRE(c.run({ "check" }));
        UPDRAFT_COMPARE(c.fix().installed, std::string("2.0.0")); // and it may come again
    }

    // The same, but the policy is signed by a fleet server that somebody else has.
    void theServersWordTakesNoComputerBack()
    {
        Computer c;
        std::string server;
        const auto args = [&](test::TestFleet& f)
        {
            server = f.service("server", { Right::kPolicy, Right::kSettings });
        };

        c.u.trust(args);
        const auto says = [&](Json product, Json extra = Json(Json::Object{}))
        {
            extra.set("serial", ++c.serial).set("products", Json().set("fix", std::move(product)));
            const std::string text = extra.dump();
            const std::string file = c.u.root() + "/channels.json";
            UpdateFolder::put(file, text);
            UpdateFolder::put(file + ".sig", Signatures::file(DocumentKind::Policy, text, server));
            REQUIRE_MESSAGE(c.run({ "check" }), c.why);
        };

        const auto word = [&](const std::string& key, const std::string& from, const std::string& to)
        {
            std::string why;
            const auto s = StepBack::sign({ "fix", from, to, c.m.time - hours(1), c.m.time + hours(48) }, key, &why);
            REQUIRE_MESSAGE(s, why);
            return Json().set(
                "step_backs",
                Json(Json::Array{ Json().set("document", s->document).set("signatures", s->signatures) }));
        };

        c.automatic();
        REQUIRE(c.run({ "check" }));
        c.u.release("2.0.0", "FIX.BAT", &TstLegacyChoices::removable);
        says(UpdateFolder::channel("2.0.0"));
        UPDRAFT_COMPARE(c.fix().installed, std::string("2.0.0"));
        const Json lower = UpdateFolder::channel("1.0.0");
        const Json pinned = UpdateFolder::channel("2.0.0").set("pins", Json().set("host-group:all", "1.0.0"));
        c.settings.set("host_groups", Json(Json::Array{ "all" }));

        const Json recalled = UpdateFolder::channel("1.0.0").set("recalled", Json(Json::Array{ "2.0.0" }));
        for (const Json& p : { lower, recalled, pinned })
        {
            says(p);
            UPDRAFT_COMPARE(c.fix().installed, std::string("2.0.0"));
            REQUIRE_MESSAGE(contains(c.fix().text + c.fix().state.text, "administrator"), c.fix().text);
        }

        says(lower, word(server, "2.0.0", "1.0.0"));
        UPDRAFT_COMPARE(c.fix().installed, std::string("2.0.0"));
        says(lower, word(c.u.secret(), "2.0.0", "1.0.0"));
        UPDRAFT_COMPARE(c.fix().installed, std::string("1.0.0"));
    }

    // More than fifty machines for automation: the trust file is refused here as everywhere, and what it knew still
    // counts.
    void automationStaysSmall()
    {
        Computer c;
        REQUIRE(c.run({ "check" }));
        const auto known = [&c]
        {
            for (const auto& [name, value] : c.view.facts)
            {
                if (name == "Trust file")
                {
                    return value;
                }
            }

            return std::string();
        };

        const std::string before = known();
        std::vector<std::string> many;

        for (int i = 0; i < 51; ++i)
        {
            many.push_back("001122334455" + std::to_string(1000 + i));
        }

        const auto args = [&](test::TestFleet& f)
        {
            f.automation("bot", { "command:check-now" }, many);
        };

        c.u.trust(args);
        REQUIRE_MESSAGE(c.run({ "check" }), c.why);
        REQUIRE_MESSAGE((known().starts_with(before + ". The newest was refused: ") && contains(known(), "50")),
                        known());
        const auto dropMachine = [&](test::TestFleet& f)
        {
            f.account("bot").machines.pop_back();
        };

        c.u.trust(dropMachine);
        REQUIRE_MESSAGE(c.run({ "check" }), c.why);
        REQUIRE_MESSAGE((!before.empty() && known() != before && !contains(known(), "refused")), known());
    }

    // A version that changes data one way says so, and then a person cannot go back; the publisher still can.
    void aVersionThatCannotBeUndone()
    {
        Computer c;
        REQUIRE(c.run({ "install", "fix" }));
        const auto change = [](Json& a, Json& m)
        {
            removable(a, m);
            m.set("undo_allowed", false);
        };

        c.offer("2.0.0", change);
        REQUIRE(c.run({ "install", "fix" }));
        REQUIRE(!c.run({ "rollback", "fix" }));
        REQUIRE(contains(c.why, "does not allow going back from 2.0.0"));
        UPDRAFT_COMPARE(c.m.installedRuns.size(), std::size_t(0));
        const auto allowDowngrade = [](Json&, Json& m)
        {
            m.set("downgrade_allowed", true);
        };

        c.u.release("1.0.0", "FIX.BAT", allowDowngrade);
        REQUIRE_MESSAGE(c.run({ "rollback", "fix" }), c.why);
    }

    // As on the agent: a person may undo an update for a while, and the settings say how long.
    void howLongAnUpdateCanBeUndone()
    {
        const auto updated = [](Computer& c)
        {
            REQUIRE(c.run({ "install", "fix" }));
            c.offer("2.0.0", &TstLegacyChoices::removable);
            REQUIRE(c.run({ "install", "fix" }));
        };

        Computer c;
        updated(c);
        c.m.time += std::chrono::hours(72);
        REQUIRE(!c.run({ "rollback", "fix" }));
        REQUIRE(contains(c.why, "more than 72 hours ago"));
        c.settings.set("undo_window_hours", 0);
        REQUIRE(!c.run({ "rollback", "fix" }));
        REQUIRE(contains(c.why, "turned off"));
        c.settings.set("undo_window_hours", 100);
        REQUIRE_MESSAGE(c.run({ "rollback", "fix" }), c.why);
        Computer late;
        updated(late);
        late.m.time += std::chrono::hours(500);
        const auto change = [](Json&, Json& m)
        {
            m.set("downgrade_allowed", true);
        };

        late.u.release("1.0.0", "FIX.BAT", change);
        REQUIRE_MESSAGE(late.run({ "rollback", "fix" }), late.why); // its publisher let people go back to it
        Computer wrong;
        updated(wrong);
        wrong.m.time -= std::chrono::hours(5); // the clock went back: nobody knows how long ago that was
        REQUIRE(!wrong.run({ "rollback", "fix" }));
        REQUIRE(contains(wrong.why, "is not known"));
    }

    // An uninstaller that fails is not run again at every check.
    void aFailedWayBackWaitsForAPerson()
    {
        Computer c;
        REQUIRE(c.run({ "install", "fix" }));
        c.offer("2.0.0", &TstLegacyChoices::removable);
        REQUIRE(c.run({ "install", "fix" }));
        c.automatic();

        c.m.installedResult =
        {
            End::Exited,
            7,
            {}
        };

        c.u.policy(++c.serial);
        c.run({ "check" });
        c.run({ "check" });
        UPDRAFT_COMPARE(c.m.installedRuns.size(), std::size_t(1));
        UPDRAFT_COMPARE(c.fix().installed, std::string("2.0.0"));
        UPDRAFT_COMPARE(c.fix().state.text, std::string("Failed"));
    }

    void whyItCannotGoBack()
    {
        Computer c;
        REQUIRE(c.run({ "install", "fix" }));
        c.offer("2.0.0");
        REQUIRE(c.run({ "install", "fix" }));
        const std::size_t before = c.runs();
        REQUIRE(!c.run({ "rollback", "fix" }));
        REQUIRE(contains(c.why, "names no way to uninstall it"));
        c.u.policy(++c.serial, UpdateFolder::channel("2.0.0").set("recalled", Json(Json::Array{ "1.0.0" })));
        REQUIRE(!c.run({ "rollback", "fix" }));
        REQUIRE(contains(c.why, "recalled"));
        UPDRAFT_COMPARE(c.runs(), before);
        UPDRAFT_COMPARE(c.fix().installed, std::string("2.0.0"));
        c.u.policy(++c.serial, UpdateFolder::channel("2.0.0"));
        c.u.put(c.u.releaseFolder("1.0.0") + "/FIX.BAT", "changed");
        c.m.replacesAll = true; // an application that is simply replaced needs no uninstaller
        REQUIRE(!c.run({ "rollback", "fix" }));
        REQUIRE(contains(c.why, "not the file the publisher approved"));
        c.u.release("1.0.0");
        REQUIRE_MESSAGE(c.run({ "rollback", "fix" }), c.why);
        UPDRAFT_COMPARE(c.fix().installed, std::string("1.0.0"));
    }

    void installsAgain()
    {
        Computer c;
        REQUIRE(!c.run({ "reinstall", "fix" }));
        REQUIRE(c.run({ "install", "fix" }));
        c.offer("2.0.0");
        REQUIRE_MESSAGE(c.run({ "reinstall", "fix" }), c.why);
        UPDRAFT_COMPARE(c.runs(), std::size_t(2));
        UPDRAFT_COMPARE(c.fix().installed, std::string("1.0.0"));
        REQUIRE(c.fix().canInstall); // 2.0.0 is still on offer
    }

    void aFailedHealthCheckGoesBack()
    {
        Computer c;
        const auto checked = [&](bool with)
        {
            Json p = Json().set("name", "fix");

            if (with)
            {
                p.set("health_check", Json(Json::Array{ "/opt/acme/ok", "-q" })).set("health_check_timeout_ms", 5000);
            }

            c.settings.set("products", Json(Json::Array{ p }));
        };

        checked(true);
        REQUIRE(c.run({ "install", "fix" }));
        UPDRAFT_COMPARE(c.m.installedRuns.back().timeoutSeconds, 5);
        c.m.replacesAll = true;

        c.m.installedResult =
        {
            End::Exited,
            3,
            {}
        };

        c.offer("2.0.0");
        REQUIRE(!c.run({ "install", "fix" }));
        REQUIRE(contains(c.why, "Health check failed (code 3), back to 1.0.0"));
        UPDRAFT_COMPARE(c.fix().installed, std::string("1.0.0"));
        c.m.replacesAll = false;
        c.offer("3.0.0");
        REQUIRE(!c.run({ "install", "fix" })); // no way back: it says so, and what is there now
        REQUIRE(contains(c.why, "names no way to uninstall it"));
        UPDRAFT_COMPARE(c.fix().installed, std::string("3.0.0"));
        UPDRAFT_COMPARE(c.fix().state.text, std::string("Failed"));
        c.m.tellsEnds = false; // Mac OS 9
        c.offer("4.0.0");
        REQUIRE(!c.run({ "install", "fix" }));
        REQUIRE(contains(c.why, "cannot run the health check"));
    }

    void checksWhoApprovedIt()
    {
        Computer c;
        const auto by = [](const char* name)
        {
            return [name](Json& a, Json&)
            {
                a.set("installer", Json().set("type", "custom").set("signer", Json().set("subject", name)));
            };
        };

        c.m.approvers = true;
        c.offer("1.1.0", by("Somebody"));
        REQUIRE(!c.run({ "install", "fix" }));
        REQUIRE(contains(c.why, "signed by ACME"));
        UPDRAFT_COMPARE(c.runs(), std::size_t(0));
        c.offer("1.2.0", by("ACME"));
        REQUIRE_MESSAGE(c.run({ "install", "fix" }), c.why);
    }

    void whatTheMenusOffer()
    {
        Computer c;
        Contents w;
        const auto look = [&]
        {
            w.show(c.view);
        };

        REQUIRE(c.run({ "check" }));
        look();
        REQUIRE((w.can(Action::Pause) && !w.can(Action::Resume) && w.can(Action::AtTime) &&
                 !w.can(Action::NextWindow) && w.can(Action::Skip) && !w.can(Action::OfferAgain)));
        REQUIRE((!w.can(Action::RollBack) && !w.can(Action::Reinstall)));
        REQUIRE((w.task(Action::AtTime, "2026-12-24 02:00").arguments ==
                 std::vector<std::string>{ "later", "fix", "2026-12-24T02:00" }));
        REQUIRE(
            (w.question(Action::Channel, c.m.time)->line && w.question(Action::Channel, c.m.time)->answer == "stable"));
        REQUIRE(!w.question(Action::Install, c.m.time));
        REQUIRE(Contents::problem(Action::AtTime, w.question(Action::AtTime, c.m.time)->answer, c.m.time).empty());
        REQUIRE(!Contents::problem(Action::AtTime, "soon", c.m.time).empty());
        REQUIRE(!Contents::problem(Action::Channel, "a b", c.m.time).empty());
        REQUIRE(Contents::problem(Action::Channel, "beta", c.m.time).empty());

        REQUIRE(c.run({ "install", "fix" }));
        c.offer("2.0.0");

        c.m.result =
        {
            End::Exited,
            9,
            {}
        };

        REQUIRE(!c.run({ "install", "fix" }));

        c.m.result =
        {
            End::Exited,
            0,
            {}
        };

        REQUIRE(c.run({ "install", "fix" }));
        look();
        REQUIRE((w.can(Action::RollBack) && w.can(Action::Reinstall) && !w.can(Action::Skip)));
        REQUIRE(contains(w.question(Action::RollBack, c.m.time)->text, "from fix 2.0.0 to 1.0.0"));
        UPDRAFT_COMPARE(w.rows(Contents::Tab::History).size(), std::size_t(3));
        w.filter(Contents::Filter::Problems);
        UPDRAFT_COMPARE(w.rows(Contents::Tab::History).size(), std::size_t(1));
        REQUIRE(contains(w.copied(0), "fix 2.0.0  Failed  Ended with code 9"));
        REQUIRE(w.copied(1).empty());
        w.filter(Contents::Filter::Installs);
        UPDRAFT_COMPARE(w.rows(Contents::Tab::History).size(), std::size_t(2));
    }

    static Contents three()
    {
        legacy::View v;
        const auto add = [&](const char* name, const char* state, bool can)
        {
            legacy::View::Software s;
            s.name = s.title = name, s.target = "2.0", s.channel = "stable", s.state.text = state, s.canInstall = can;
            v.software.push_back(s);
        };

        add("Fonts", "Ready", true);
        add("Paint Shop", "Up to date", false);
        add("Paint Tools", "Ready", true);
        v.canUpdate = true;

        v.history =
        {
            {
                "2026-12-24 09:00",
                "Paint Tools",
                "1.0",
                { legacy::View::Tone::Success, "Installed" },
                ""
            },
            {
                "2026-12-23 09:00",
                "Fonts",
                "2.0",
                { legacy::View::Tone::Danger, "Failed" },
                "Disk is full"
            },
            {
                "2026-12-22 09:00",
                "Fonts",
                "1.0",
                { legacy::View::Tone::Success, "Installed" },
                ""
            }
        };

        Contents w;
        w.show(v);
        return w;
    }

    // What the search hides can't be acted on, and what is chosen stays chosen while it is shown.
    void lookingForAnUpdate()
    {
        using Tab = Contents::Tab;
        Contents w = three();
        w.select(2);
        w.seek(Tab::Updates, "  tools PAINT ");
        UPDRAFT_COMPARE(w.sought(Tab::Updates), std::string("tools PAINT"));
        UPDRAFT_COMPARE(w.rows(Tab::Updates).size(), std::size_t(1));
        UPDRAFT_COMPARE(w.row(), 0);
        UPDRAFT_COMPARE(w.selected(), std::string("Paint Tools"));
        REQUIRE(w.can(Action::Install));
        UPDRAFT_COMPARE(w.ready(), 2); // all of them, as "Update Now" does
        w.seek(Tab::Updates, "fonts");
        UPDRAFT_COMPARE(w.task(Action::Install).arguments.back(), std::string("Fonts"));
        w.select(5);
        UPDRAFT_COMPARE(w.selected(), std::string("Fonts"));
        w.seek(Tab::Updates, "zzz");
        REQUIRE((w.rows(Tab::Updates).empty() && w.selected().empty() && !w.can(Action::Install) &&
                 !w.can(Action::Skip) && w.can(Action::UpdateAll)));
        UPDRAFT_COMPARE(w.detail().title, std::string("Nothing matches"));
        w.seek(Tab::Updates, "");
        UPDRAFT_COMPARE(w.rows(Tab::Updates).size(), std::size_t(3));
        w.seek(Tab::Updates, "ready"); // the state counts as well
        UPDRAFT_COMPARE(w.rows(Tab::Updates).size(), std::size_t(2));
        REQUIRE((w.sought(Tab::History).empty() && w.sought(Tab::Software).empty()));
    }

    void lookingThroughTheHistory()
    {
        using Tab = Contents::Tab;
        Contents w = three();
        w.seek(Tab::History, "fonts");
        UPDRAFT_COMPARE(w.rows(Tab::History).size(), std::size_t(2));
        REQUIRE(contains(w.copied(0), "Disk is full"));
        w.filter(Contents::Filter::Installs); // both go together
        UPDRAFT_COMPARE(w.rows(Tab::History).size(), std::size_t(1));
        REQUIRE(contains(w.copied(0), "Fonts 1.0"));
        UPDRAFT_COMPARE(w.narrowed(Tab::History), std::string("Installs"));
        w.seek(Tab::History, "disk 12-23");
        REQUIRE((w.rows(Tab::History).empty() && w.copied(0).empty()));
        w.filter(Contents::Filter::Everything);
        UPDRAFT_COMPARE(w.rows(Tab::History).size(), std::size_t(1));
        w.seek(Tab::Computer, "x");
        REQUIRE(w.sought(Tab::Computer).empty());
    }
};

UPDRAFT_CASE(TstLegacyChoices, pausedInstallsNothingByItself)
UPDRAFT_CASE(TstLegacyChoices, aSkippedVersionIsNotOffered)
UPDRAFT_CASE(TstLegacyChoices, installsAtTheChosenTime)
UPDRAFT_CASE(TstLegacyChoices, waitsForTheWindow)
UPDRAFT_CASE(TstLegacyChoices, thePublisherForcesAfterAWhile)
UPDRAFT_CASE(TstLegacyChoices, changesTheChannel)
UPDRAFT_CASE(TstLegacyChoices, goesBackToTheVersionBefore)
UPDRAFT_CASE(TstLegacyChoices, thePublisherTakesAVersionBack)
UPDRAFT_CASE(TstLegacyChoices, aFailedWayBackWaitsForAPerson)
UPDRAFT_CASE(TstLegacyChoices, aVersionThatCannotBeUndone)
UPDRAFT_CASE(TstLegacyChoices, howLongAnUpdateCanBeUndone)
UPDRAFT_CASE(TstLegacyChoices, whyItCannotGoBack)
UPDRAFT_CASE(TstLegacyChoices, installsAgain)
UPDRAFT_CASE(TstLegacyChoices, aFailedHealthCheckGoesBack)
UPDRAFT_CASE(TstLegacyChoices, checksWhoApprovedIt)
UPDRAFT_CASE(TstLegacyChoices, whatTheMenusOffer)
UPDRAFT_CASE(TstLegacyChoices, lookingForAnUpdate)
UPDRAFT_CASE(TstLegacyChoices, lookingThroughTheHistory)
UPDRAFT_CASE(TstLegacyChoices, theServersWordTakesNoComputerBack)
UPDRAFT_CASE(TstLegacyChoices, automationStaysSmall)
