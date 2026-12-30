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

            legacy::Cli cli(m, u.state());
            const int code = cli.run(args);

            REQUIRE(code != legacy::Cli::Usage);
            view = legacy::View::fromIni(cli.view().ini());
            why = cli.error();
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
        Computer computer;

        computer.automatic();
        REQUIRE(computer.run({ "pause" }));
        REQUIRE((computer.view.paused && contains(computer.view.status.text, "Paused")));
        REQUIRE(computer.run({ "check" }));
        UPDRAFT_COMPARE(computer.runs(), std::size_t(0));
        REQUIRE(computer.run({ "install", "fix" })); // a person still may
        computer.offer("1.1.0");
        REQUIRE(computer.run({ "check" }));
        UPDRAFT_COMPARE(computer.runs(), std::size_t(1));
        REQUIRE(computer.run({ "resume" }));
        REQUIRE(!computer.view.paused);
        UPDRAFT_COMPARE(computer.runs(), std::size_t(2));
    }

    void aSkippedVersionIsNotOffered()
    {
        Computer computer;

        computer.automatic();
        computer.settings.set("maintenance_window", Json().set("start", "00:00").set("end", "00:00"));
        REQUIRE(computer.run({ "pause" }));
        REQUIRE(computer.run({ "skip", "fix" }));
        REQUIRE(computer.run({ "resume" }));
        REQUIRE((computer.fix().skipped && !computer.view.canUpdate));
        UPDRAFT_COMPARE(computer.fix().state.text, std::string("Skipped"));
        REQUIRE(computer.run({ "install-all" }));
        UPDRAFT_COMPARE(computer.runs(), std::size_t(0));
        computer.offer("1.1.0"); // a newer one is offered again
        REQUIRE(computer.run({ "check" }));
        UPDRAFT_COMPARE(computer.fix().installed, std::string("1.1.0"));
        REQUIRE(!computer.run({ "skip", "fix" }));
        REQUIRE(contains(computer.why, "nothing to skip"));

        Computer otherComputer;

        REQUIRE(otherComputer.run({ "skip", "fix" }));
        REQUIRE(otherComputer.run({ "unskip", "fix" }));
        UPDRAFT_COMPARE(otherComputer.fix().state.text, std::string("Ready"));
    }

    void installsAtTheChosenTime()
    {
        Computer computer; // "ask": choosing a time is the yes
        const std::string at = computer.local(computer.m.time + hours(5));

        REQUIRE(!computer.run({ "later", "fix", "window" }));
        REQUIRE(contains(computer.why, "maintenance_window"));
        REQUIRE(computer.run({ "later", "fix", at }));
        UPDRAFT_COMPARE(computer.fix().state.text, std::string("Scheduled"));
        REQUIRE(contains(computer.fix().text, at));
        computer.m.time += hours(4);
        REQUIRE(computer.run({ "check" }));
        UPDRAFT_COMPARE(computer.runs(), std::size_t(0));
        computer.m.time += hours(2);
        REQUIRE(computer.run({ "check" }));
        UPDRAFT_COMPARE(computer.runs(), std::size_t(1));
        UPDRAFT_COMPARE(computer.fix().installed, std::string("1.0.0"));

        std::string why;
        for (const char* bad :
             { "", "tomorrow", "2026-13-01 02:00", "2026-12-20 02:00", "2036-12-20 02:00", "2026-12-23" })
        {
            REQUIRE_MESSAGE(!Engine::laterTime(bad, computer.m.time, &why), bad);
        }

        const auto change = [](Json& a, Json&)
        {
            a.set("installer", Json().set("type", "custom").set("attended", true));
        };

        computer.offer("1.1.0", change);
        REQUIRE(!computer.run({ "later", "fix", computer.local(computer.m.time + hours(5)) }));
        REQUIRE(contains(computer.why, "asks questions"));
    }

    // The settings' window holds back what installs by itself, never what a person starts.
    void waitsForTheWindow()
    {
        Computer computer;

        computer.automatic();

        const auto now = base::LocalTime::fromUtc(computer.m.time);

        const auto clock = [&](int plus)
        {
            char t[8];

            std::snprintf(t, sizeof t, "%02d:00", (now.hour + plus) % 24);
            return std::string(t);
        };

        computer.settings.set("maintenance_window", Json().set("start", clock(3)).set("end", clock(5)));
        REQUIRE(computer.run({ "check" }));
        UPDRAFT_COMPARE(computer.runs(), std::size_t(0));
        UPDRAFT_COMPARE(computer.fix().state.text, std::string("Scheduled"));
        REQUIRE((computer.fix().canInstall && computer.fix().canWindow));
        computer.m.time += hours(4);
        REQUIRE(computer.run({ "check" }));
        UPDRAFT_COMPARE(computer.runs(), std::size_t(1));

        Computer otherComputer; // a product's own schedule instead; "later … window" means the next time it allows

        otherComputer.settings.set(
            "products",
            Json(Json::Array
            {
                Json()
                    .set("name", "fix")
                    .set("install_schedule", Json().set("at", clock(3)).set("duration_minutes", 60))
            }));
        REQUIRE(otherComputer.run({ "later", "fix", "window" }));
        otherComputer.m.time += hours(1);
        REQUIRE(otherComputer.run({ "check" }));
        UPDRAFT_COMPARE(otherComputer.runs(), std::size_t(0));
        otherComputer.m.time += hours(2);
        REQUIRE(otherComputer.run({ "check" }));
        UPDRAFT_COMPARE(otherComputer.runs(), std::size_t(1));
    }

    void thePublisherForcesAfterAWhile()
    {
        Computer computer;
        const Json stable = Json().set("version", "1.0.0").set("force_after_hours", 24);

        computer.u.policy(++computer.serial, Json().set("channels", Json().set("stable", stable)));
        REQUIRE(computer.run({ "check" }));
        computer.m.time += hours(23);
        REQUIRE(computer.run({ "check" }));
        UPDRAFT_COMPARE(computer.runs(), std::size_t(0));
        computer.m.time += hours(2);
        REQUIRE(computer.run({ "check" }));
        UPDRAFT_COMPARE(computer.runs(), std::size_t(1));
    }

    void changesTheChannel()
    {
        Computer computer;

        computer.u.release("2.0.0");
        computer.u.policy(
            ++computer.serial,
            Json().set(
                "channels",
                Json().set("stable", Json().set("version", "1.0.0")).set("beta", Json().set("version", "2.0.0"))));
        REQUIRE(!computer.run({ "channel", "fix", "nightly" }));
        REQUIRE(contains(computer.why, "no channel \"nightly\""));
        REQUIRE(computer.run({ "channel", "fix", "beta" }));
        UPDRAFT_COMPARE(computer.fix().target, std::string("2.0.0"));
        REQUIRE(computer.run({ "check" })); // it is remembered
        UPDRAFT_COMPARE(computer.fix().channel, std::string("beta"));
    }

    void goesBackToTheVersionBefore()
    {
        Computer computer;

        REQUIRE(computer.run({ "install", "fix" }));
        REQUIRE(computer.fix().previous.empty());
        computer.offer("2.0.0", &TstLegacyChoices::removable);
        REQUIRE(computer.run({ "install", "fix" }));
        UPDRAFT_COMPARE(computer.fix().previous, std::string("1.0.0"));

        computer.m.installedResult =
        {
            End::Exited,
            7,
            {}
        };

        REQUIRE(!computer.run({ "rollback", "fix" })); // its uninstaller failed: 2.0.0 is still there
        REQUIRE(contains(computer.why, "ended with code 7"));
        UPDRAFT_COMPARE(computer.fix().installed, std::string("2.0.0"));

        computer.m.installedResult =
        {
            End::Exited,
            0,
            {}
        };

        REQUIRE_MESSAGE(computer.run({ "rollback", "fix" }), computer.why);
        UPDRAFT_COMPARE(computer.m.installedRuns.back().file, std::string("/opt/acme/remove"));
        REQUIRE((computer.m.installedRuns.back().args == std::vector<std::string>{ "/dir=C:\\ACME" }));
        UPDRAFT_COMPARE(computer.fix().installed, std::string("1.0.0"));
        REQUIRE((computer.fix().skipped && computer.fix().previous.empty()));
        computer.automatic();

        const std::size_t before = computer.runs();

        REQUIRE(computer.run({ "check" })); // and does not come back by itself
        UPDRAFT_COMPARE(computer.runs(), before);
    }

    // Nobody has to do anything by hand when the publisher takes a version back, even a recalled one.
    void thePublisherTakesAVersionBack()
    {
        Computer computer;

        REQUIRE(computer.run({ "install", "fix" }));
        computer.offer("2.0.0", &TstLegacyChoices::removable);
        REQUIRE(computer.run({ "install", "fix" }));
        computer.u.policy(++computer.serial,
                          UpdateFolder::channel("1.0.0").set("recalled", Json(Json::Array{ "2.0.0" })));
        REQUIRE(computer.run({ "check" }));
        REQUIRE(contains(computer.fix().state.text, "Ready"));
        computer.automatic();
        REQUIRE_MESSAGE(computer.run({ "check" }), computer.why);
        UPDRAFT_COMPARE(computer.m.installedRuns.size(), std::size_t(1)); // the uninstaller of 2.0.0
        UPDRAFT_COMPARE(computer.fix().installed, std::string("1.0.0"));
        REQUIRE(!computer.fix().skipped); // it was not a person's decision
        computer.u.policy(++computer.serial, UpdateFolder::channel("2.0.0"));
        REQUIRE(computer.run({ "check" }));
        UPDRAFT_COMPARE(computer.fix().installed, std::string("2.0.0")); // and it may come again
    }

    // The same, but the policy is signed by a fleet server that somebody else has.
    void theServersWordTakesNoComputerBack()
    {
        Computer computer;
        std::string server;

        const auto args = [&](test::TestFleet& f)
        {
            server = f.service("server", { Right::kPolicy, Right::kSettings });
        };

        computer.u.trust(args);

        const auto says = [&](Json product, Json extra = Json(Json::Object{}))
        {
            extra.set("serial", ++computer.serial).set("products", Json().set("fix", std::move(product)));

            const std::string text = extra.dump();
            const std::string file = computer.u.root() + "/channels.json";

            UpdateFolder::put(file, text);
            UpdateFolder::put(file + ".sig", Signatures::file(DocumentKind::Policy, text, server));
            REQUIRE_MESSAGE(computer.run({ "check" }), computer.why);
        };

        const auto word = [&](const std::string& key, const std::string& from, const std::string& to)
        {
            std::string why;
            const auto signature =
                StepBack::sign({ "fix", from, to, computer.m.time - hours(1), computer.m.time + hours(48) }, key, &why);

            REQUIRE_MESSAGE(signature, why);
            return Json().set(
                "step_backs",
                Json(Json::Array
                {
                    Json().set("document", signature->document).set("signatures", signature->signatures)
                }));
        };

        computer.automatic();
        REQUIRE(computer.run({ "check" }));
        computer.u.release("2.0.0", "FIX.BAT", &TstLegacyChoices::removable);
        says(UpdateFolder::channel("2.0.0"));
        UPDRAFT_COMPARE(computer.fix().installed, std::string("2.0.0"));

        const Json lower = UpdateFolder::channel("1.0.0");
        const Json pinned = UpdateFolder::channel("2.0.0").set("pins", Json().set("host-group:all", "1.0.0"));

        computer.settings.set("host_groups", Json(Json::Array{ "all" }));

        const Json recalled = UpdateFolder::channel("1.0.0").set("recalled", Json(Json::Array{ "2.0.0" }));
        for (const Json& p : { lower, recalled, pinned })
        {
            says(p);
            UPDRAFT_COMPARE(computer.fix().installed, std::string("2.0.0"));
            REQUIRE_MESSAGE(contains(computer.fix().text + computer.fix().state.text, "administrator"),
                            computer.fix().text);
        }

        says(lower, word(server, "2.0.0", "1.0.0"));
        UPDRAFT_COMPARE(computer.fix().installed, std::string("2.0.0"));
        says(lower, word(computer.u.secret(), "2.0.0", "1.0.0"));
        UPDRAFT_COMPARE(computer.fix().installed, std::string("1.0.0"));
    }

    // More than fifty machines for automation: the trust file is refused here as everywhere, and what it knew still
    // counts.
    void automationStaysSmall()
    {
        Computer computer;

        REQUIRE(computer.run({ "check" }));

        const auto known = [&computer]
        {
            for (const auto& [name, value] : computer.view.facts)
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

        computer.u.trust(args);
        REQUIRE_MESSAGE(computer.run({ "check" }), computer.why);
        REQUIRE_MESSAGE((known().starts_with(before + ". The newest was refused: ") && contains(known(), "50")),
                        known());

        const auto dropMachine = [&](test::TestFleet& f)
        {
            f.account("bot").machines.pop_back();
        };

        computer.u.trust(dropMachine);
        REQUIRE_MESSAGE(computer.run({ "check" }), computer.why);
        REQUIRE_MESSAGE((!before.empty() && known() != before && !contains(known(), "refused")), known());
    }

    // A version that changes data one way says so, and then a person cannot go back; the publisher still can.
    void aVersionThatCannotBeUndone()
    {
        Computer computer;

        REQUIRE(computer.run({ "install", "fix" }));

        const auto change = [](Json& a, Json& m)
        {
            removable(a, m);
            m.set("undo_allowed", false);
        };

        computer.offer("2.0.0", change);
        REQUIRE(computer.run({ "install", "fix" }));
        REQUIRE(!computer.run({ "rollback", "fix" }));
        REQUIRE(contains(computer.why, "does not allow going back from 2.0.0"));
        UPDRAFT_COMPARE(computer.m.installedRuns.size(), std::size_t(0));

        const auto allowDowngrade = [](Json&, Json& m)
        {
            m.set("downgrade_allowed", true);
        };

        computer.u.release("1.0.0", "FIX.BAT", allowDowngrade);
        REQUIRE_MESSAGE(computer.run({ "rollback", "fix" }), computer.why);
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

        Computer computer;

        updated(computer);
        computer.m.time += std::chrono::hours(72);
        REQUIRE(!computer.run({ "rollback", "fix" }));
        REQUIRE(contains(computer.why, "more than 72 hours ago"));
        computer.settings.set("undo_window_hours", 0);
        REQUIRE(!computer.run({ "rollback", "fix" }));
        REQUIRE(contains(computer.why, "turned off"));
        computer.settings.set("undo_window_hours", 100);
        REQUIRE_MESSAGE(computer.run({ "rollback", "fix" }), computer.why);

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
        Computer computer;

        REQUIRE(computer.run({ "install", "fix" }));
        computer.offer("2.0.0", &TstLegacyChoices::removable);
        REQUIRE(computer.run({ "install", "fix" }));
        computer.automatic();

        computer.m.installedResult =
        {
            End::Exited,
            7,
            {}
        };

        computer.u.policy(++computer.serial);
        computer.run({ "check" });
        computer.run({ "check" });
        UPDRAFT_COMPARE(computer.m.installedRuns.size(), std::size_t(1));
        UPDRAFT_COMPARE(computer.fix().installed, std::string("2.0.0"));
        UPDRAFT_COMPARE(computer.fix().state.text, std::string("Failed"));
    }

    void whyItCannotGoBack()
    {
        Computer computer;

        REQUIRE(computer.run({ "install", "fix" }));
        computer.offer("2.0.0");
        REQUIRE(computer.run({ "install", "fix" }));

        const std::size_t before = computer.runs();

        REQUIRE(!computer.run({ "rollback", "fix" }));
        REQUIRE(contains(computer.why, "names no way to uninstall it"));
        computer.u.policy(++computer.serial,
                          UpdateFolder::channel("2.0.0").set("recalled", Json(Json::Array{ "1.0.0" })));
        REQUIRE(!computer.run({ "rollback", "fix" }));
        REQUIRE(contains(computer.why, "recalled"));
        UPDRAFT_COMPARE(computer.runs(), before);
        UPDRAFT_COMPARE(computer.fix().installed, std::string("2.0.0"));
        computer.u.policy(++computer.serial, UpdateFolder::channel("2.0.0"));
        computer.u.put(computer.u.releaseFolder("1.0.0") + "/FIX.BAT", "changed");
        computer.m.replacesAll = true; // an application that is simply replaced needs no uninstaller
        REQUIRE(!computer.run({ "rollback", "fix" }));
        REQUIRE(contains(computer.why, "not the file the publisher approved"));
        computer.u.release("1.0.0");
        REQUIRE_MESSAGE(computer.run({ "rollback", "fix" }), computer.why);
        UPDRAFT_COMPARE(computer.fix().installed, std::string("1.0.0"));
    }

    void installsAgain()
    {
        Computer computer;

        REQUIRE(!computer.run({ "reinstall", "fix" }));
        REQUIRE(computer.run({ "install", "fix" }));
        computer.offer("2.0.0");
        REQUIRE_MESSAGE(computer.run({ "reinstall", "fix" }), computer.why);
        UPDRAFT_COMPARE(computer.runs(), std::size_t(2));
        UPDRAFT_COMPARE(computer.fix().installed, std::string("1.0.0"));
        REQUIRE(computer.fix().canInstall); // 2.0.0 is still on offer
    }

    void aFailedHealthCheckGoesBack()
    {
        Computer computer;

        const auto checked = [&](bool with)
        {
            Json json = Json().set("name", "fix");

            if (with)
            {
                json.set("health_check", Json(Json::Array{ "/opt/acme/ok", "-q" }))
                    .set("health_check_timeout_ms", 5000);
            }

            computer.settings.set("products", Json(Json::Array{ json }));
        };

        checked(true);
        REQUIRE(computer.run({ "install", "fix" }));
        UPDRAFT_COMPARE(computer.m.installedRuns.back().timeoutSeconds, 5);
        computer.m.replacesAll = true;

        computer.m.installedResult =
        {
            End::Exited,
            3,
            {}
        };

        computer.offer("2.0.0");
        REQUIRE(!computer.run({ "install", "fix" }));
        REQUIRE(contains(computer.why, "Health check failed (code 3), back to 1.0.0"));
        UPDRAFT_COMPARE(computer.fix().installed, std::string("1.0.0"));
        computer.m.replacesAll = false;
        computer.offer("3.0.0");
        REQUIRE(!computer.run({ "install", "fix" })); // no way back: it says so, and what is there now
        REQUIRE(contains(computer.why, "names no way to uninstall it"));
        UPDRAFT_COMPARE(computer.fix().installed, std::string("3.0.0"));
        UPDRAFT_COMPARE(computer.fix().state.text, std::string("Failed"));
        computer.m.tellsEnds = false; // Mac OS 9
        computer.offer("4.0.0");
        REQUIRE(!computer.run({ "install", "fix" }));
        REQUIRE(contains(computer.why, "cannot run the health check"));
    }

    void checksWhoApprovedIt()
    {
        Computer computer;

        const auto by = [](const char* name)
        {
            return [name](Json& a, Json&)
            {
                a.set("installer", Json().set("type", "custom").set("signer", Json().set("subject", name)));
            };
        };

        computer.m.approvers = true;
        computer.offer("1.1.0", by("Somebody"));
        REQUIRE(!computer.run({ "install", "fix" }));
        REQUIRE(contains(computer.why, "signed by ACME"));
        UPDRAFT_COMPARE(computer.runs(), std::size_t(0));
        computer.offer("1.2.0", by("ACME"));
        REQUIRE_MESSAGE(computer.run({ "install", "fix" }), computer.why);
    }

    void whatTheMenusOffer()
    {
        Computer computer;
        Contents contents;

        const auto look = [&]
        {
            contents.show(computer.view);
        };

        REQUIRE(computer.run({ "check" }));
        look();
        REQUIRE((contents.can(Action::Pause) && !contents.can(Action::Resume) && contents.can(Action::AtTime) &&
                 !contents.can(Action::NextWindow) && contents.can(Action::Skip) && !contents.can(Action::OfferAgain)));
        REQUIRE((!contents.can(Action::RollBack) && !contents.can(Action::Reinstall)));
        REQUIRE((contents.task(Action::AtTime, "2026-12-24 02:00").arguments ==
                 std::vector<std::string>{ "later", "fix", "2026-12-24T02:00" }));
        REQUIRE((contents.question(Action::Channel, computer.m.time)->line &&
                 contents.question(Action::Channel, computer.m.time)->answer == "stable"));
        REQUIRE(!contents.question(Action::Install, computer.m.time));
        REQUIRE(Contents::problem(Action::AtTime, contents.question(Action::AtTime, computer.m.time)->answer,
                                  computer.m.time)
                    .empty());
        REQUIRE(!Contents::problem(Action::AtTime, "soon", computer.m.time).empty());
        REQUIRE(!Contents::problem(Action::Channel, "a b", computer.m.time).empty());
        REQUIRE(Contents::problem(Action::Channel, "beta", computer.m.time).empty());

        REQUIRE(computer.run({ "install", "fix" }));
        computer.offer("2.0.0");

        computer.m.result =
        {
            End::Exited,
            9,
            {}
        };

        REQUIRE(!computer.run({ "install", "fix" }));

        computer.m.result =
        {
            End::Exited,
            0,
            {}
        };

        REQUIRE(computer.run({ "install", "fix" }));
        look();
        REQUIRE((contents.can(Action::RollBack) && contents.can(Action::Reinstall) && !contents.can(Action::Skip)));
        REQUIRE(contains(contents.question(Action::RollBack, computer.m.time)->text, "from fix 2.0.0 to 1.0.0"));
        UPDRAFT_COMPARE(contents.rows(Contents::Tab::History).size(), std::size_t(3));
        contents.filter(Contents::Filter::Problems);
        UPDRAFT_COMPARE(contents.rows(Contents::Tab::History).size(), std::size_t(1));
        REQUIRE(contains(contents.copied(0), "fix 2.0.0  Failed  Ended with code 9"));
        REQUIRE(contents.copied(1).empty());
        REQUIRE((contents.aboutEvent(0).title == "fix 2.0.0: Failed" &&
                 contains(contents.aboutEvent(0).text, "Ended with code 9")));
        REQUIRE((contents.aboutEvent(1).title == "Nothing is selected" && contents.aboutEvent(1).text.empty()));
        contents.filter(Contents::Filter::Installs);
        UPDRAFT_COMPARE(contents.rows(Contents::Tab::History).size(), std::size_t(2));
    }

    static Contents three()
    {
        legacy::View view;

        const auto add = [&](const char* name, const char* state, bool can)
        {
            legacy::View::Software software;
            software.name = software.title = name, software.target = "2.0", software.channel = "stable",
            software.state.text = state, software.canInstall = can;

            view.software.push_back(software);
        };

        add("Fonts", "Ready", true);
        add("Paint Shop", "Up to date", false);
        add("Paint Tools", "Ready", true);
        view.canUpdate = true;

        view.history =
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

        Contents contents;

        contents.show(view);
        return contents;
    }

    // What the search hides can't be acted on, and what is chosen stays chosen while it is shown.
    void lookingForAnUpdate()
    {
        using Tab = Contents::Tab;
        Contents contents = three();

        contents.select(2);
        contents.seek(Tab::Updates, "  tools PAINT ");
        UPDRAFT_COMPARE(contents.sought(Tab::Updates), std::string("tools PAINT"));
        UPDRAFT_COMPARE(contents.rows(Tab::Updates).size(), std::size_t(1));
        UPDRAFT_COMPARE(contents.row(), 0);
        UPDRAFT_COMPARE(contents.selected(), std::string("Paint Tools"));
        REQUIRE(contents.can(Action::Install));
        UPDRAFT_COMPARE(contents.ready(), 2); // all of them, as "Update Now" does
        contents.seek(Tab::Updates, "fonts");
        UPDRAFT_COMPARE(contents.task(Action::Install).arguments.back(), std::string("Fonts"));
        contents.select(5);
        UPDRAFT_COMPARE(contents.selected(), std::string("Fonts"));
        contents.seek(Tab::Updates, "zzz");
        REQUIRE((contents.rows(Tab::Updates).empty() && contents.selected().empty() && !contents.can(Action::Install) &&
                 !contents.can(Action::Skip) && contents.can(Action::UpdateAll)));
        UPDRAFT_COMPARE(contents.detail().title, std::string("Nothing matches"));
        contents.seek(Tab::Updates, "");
        UPDRAFT_COMPARE(contents.rows(Tab::Updates).size(), std::size_t(3));
        contents.seek(Tab::Updates, "ready"); // the state counts as well
        UPDRAFT_COMPARE(contents.rows(Tab::Updates).size(), std::size_t(2));
        REQUIRE((contents.sought(Tab::History).empty() && contents.sought(Tab::Software).empty()));
    }

    void lookingThroughTheHistory()
    {
        using Tab = Contents::Tab;
        Contents contents = three();

        contents.seek(Tab::History, "fonts");
        UPDRAFT_COMPARE(contents.rows(Tab::History).size(), std::size_t(2));
        REQUIRE(contains(contents.copied(0), "Disk is full"));
        contents.filter(Contents::Filter::Installs); // both go together
        UPDRAFT_COMPARE(contents.rows(Tab::History).size(), std::size_t(1));
        REQUIRE(contains(contents.copied(0), "Fonts 1.0"));
        UPDRAFT_COMPARE(contents.narrowed(Tab::History), std::string("Installs"));
        contents.seek(Tab::History, "disk 12-23");
        REQUIRE((contents.rows(Tab::History).empty() && contents.copied(0).empty()));
        contents.filter(Contents::Filter::Everything);
        UPDRAFT_COMPARE(contents.rows(Tab::History).size(), std::size_t(1));
        contents.seek(Tab::Computer, "x");
        REQUIRE(contents.sought(Tab::Computer).empty());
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
