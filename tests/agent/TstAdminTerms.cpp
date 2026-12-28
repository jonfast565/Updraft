// Administrator for a time: who gets it, that its end is written down first and comes whatever happens meanwhile, and
// what is said when it can't. The accounts are made up and so is the clock: nothing here touches an account of this
// computer.
#include "AdminTermsBench.h"
#include "support/Test.h"
#include "support/Wait.h"
#include "updraft/base/Text.h"
#include "updraft/fleet/Command.h"
#include "updraft/fleet/CommandAction.h"

using namespace updraft;
using base::Json;
using base::Text;
using std::chrono::hours;
using std::chrono::minutes;
using Is = AccountReport::Is;
using Op = fleet::AccountChange::Op;
using State = AdminTerm::State;

class TstAdminTerms
{
public:
    void itIsWrittenDownFirstAndEnds()
    {
        AdminTermsBench bench;
        std::string before;

        bench.pc.asks = [&]
        {
            if (before.empty())
            {
                before = bench.saved;
            }
        };

        UPDRAFT_COMPARE(bench.give("anna", 60), std::string("applied "));
        REQUIRE_MESSAGE((Text::contains(before, "anna") && Text::contains(before, "giving")),
                        before); // before the tool ran
        REQUIRE((bench.pc.admin("anna") == Is::Yes && bench.terms->of("anna") &&
                 bench.terms->left(*bench.terms->of("anna")) == minutes(60)));
        UPDRAFT_COMPARE(bench.history.back(),
                        std::string("anna is an administrator for 1 hour, as allowed beforehand: a printer"));
        bench.pass(minutes(59));
        bench.look();
        REQUIRE((bench.pc.admin("anna") == Is::Yes && bench.terms->left(*bench.terms->of("anna")) == minutes(1)));
        bench.pass(minutes(1));
        bench.look();
        REQUIRE((bench.pc.admin("anna") == Is::No && !bench.terms->any()));

        const auto all = bench.terms->all();

        REQUIRE((all.size() == 1 && all[0].state == State::Ended && all[0].end == "time" && all[0].added.empty()));
        REQUIRE(AdminTerm::read(all[0].toJson()) == all[0]);
        bench.start();
        UPDRAFT_COMPARE(bench.terms->all().size(), std::size_t(1)); // the fleet may not have heard yet
    }

    void whoHasTheRightsAlreadyKeepsThem()
    {
        AdminTermsBench bench;

        UPDRAFT_COMPARE(bench.give("admin", 60), std::string("applied unchanged"));
        REQUIRE((!bench.terms->any() && bench.saved.empty() && bench.pc.did.empty()));
        bench.pc.put("odd", Is::Yes, Is::Unknown);
        UPDRAFT_COMPARE(bench.give("odd", 60), std::string("refused admin-unknown"));
        UPDRAFT_COMPARE(bench.give("root", 60), std::string("refused system-account"));
        UPDRAFT_COMPARE(bench.give("nobody", 60), std::string("refused no-account"));
        bench.pc.put("off", Is::No, Is::No);
        UPDRAFT_COMPARE(bench.give("off", 60), std::string("refused account-locked"));
        REQUIRE(bench.saved.empty());
    }

    void theClockAndRestartsGainNothing()
    {
        AdminTermsBench bench;

        bench.give("anna", 60);
        bench.pass(minutes(30));
        bench.look();
        bench.now -= hours(24 * 30); // the clock is set back
        bench.look();
        REQUIRE(bench.terms->left(*bench.terms->of("anna")) == minutes(30));
        bench.boot = { "two", 60000 }; // and the machine starts again
        bench.start();
        REQUIRE(bench.terms->of("anna"));
        REQUIRE(bench.terms->left(*bench.terms->of("anna")) == minutes(29)); // the minute it runs counts too
        bench.boot.uptimeMs += 29 * 60000;
        bench.look();
        REQUIRE(bench.pc.admin("anna") == Is::No);

        bench.give("bob", 60);
        bench.now += hours(2); // set forward, or the machine slept: over
        bench.look();
        REQUIRE(bench.pc.admin("bob") == Is::No);
        bench.give("bob", 60);
        bench.boot.uptimeMs += 61 * 60000; // no agent ran while the time went by
        bench.now += minutes(61);
        bench.start();
        test::Wait::wait(1300);
        REQUIRE(bench.pc.admin("bob") == Is::No);
    }

    // Stopped between writing it down and giving, or right after giving: either way nobody was told that it worked.
    void aCrashWhileGivingTakesItBack()
    {
        for (const bool given : { false, true })
        {
            AdminTermsBench bench;
            std::string half;

            bench.pc.asks = [&]
            {
                if (half.empty())
                {
                    half = bench.saved;
                }
            };

            bench.give("anna", 60);
            bench.pc.asks = {};
            bench.pc.put("anna", Is::Yes, given ? Is::Yes : Is::No);
            bench.saved = half;
            bench.start();
            test::Wait::wait(1300);
            REQUIRE((bench.pc.admin("anna") == Is::No && !bench.terms->any()));
            UPDRAFT_COMPARE(bench.terms->all()[0].end, std::string("interrupted"));
        }
    }

    void whatCanNotBeTakenBackIsTriedAgainAndSaid()
    {
        AdminTermsBench bench;

        bench.give("anna", 60);
        bench.pc.put("admin", Is::No, Is::Yes); // anna locked everybody else out
        bench.pass(minutes(60));
        bench.look();
        REQUIRE((bench.pc.admin("anna") == Is::Yes && bench.terms->of("anna")->state == State::Kept &&
                 bench.terms->of("anna")->trouble == "last-admin"));
        REQUIRE(Text::contains(bench.history.back(), "could not be taken back (last-admin)"));

        const std::size_t said = bench.history.size();

        bench.pass(minutes(2));
        bench.look();
        UPDRAFT_COMPARE(bench.history.size(), said); // once is enough
        bench.start();                               // and a restart forgets none of it
        UPDRAFT_COMPARE(bench.terms->of("anna")->trouble, std::string("last-admin"));
        bench.pc.put("admin", Is::Yes, Is::Yes);
        bench.pc.broken = "permission";
        bench.pass(minutes(2));
        bench.look();
        UPDRAFT_COMPARE(bench.terms->of("anna")->trouble, std::string("permission"));
        bench.pc.broken.clear();
        bench.look();
        REQUIRE(bench.pc.admin("anna") == Is::Yes); // not every moment
        bench.pass(minutes(2));
        bench.look();
        REQUIRE((bench.pc.admin("anna") == Is::No && bench.terms->all()[0].trouble.empty()));
    }

    void whereNobodyAdministeredNobodyDoesAfterwards()
    {
        AdminTermsBench bench;

        bench.pc.put("admin", Is::No, Is::Yes);
        bench.give("anna", 15);
        bench.pass(minutes(15));
        bench.look();
        REQUIRE(bench.pc.admin("anna") == Is::No);
    }

    void newAdministratorsAreNamed()
    {
        AdminTermsBench bench;

        bench.give("anna", 60);
        bench.pc.put("sly", Is::Yes, Is::Yes);                                    // made with anna's rights
        UPDRAFT_COMPARE(bench.change(Op::Admin, "bob"), std::string("applied ")); // and one the fleet made
        bench.pass(minutes(60));
        bench.look();

        const auto one = bench.terms->all()[0];

        REQUIRE((one.added == std::vector<std::string>{ "sly" } &&
                 Text::contains(bench.history.back(), "new administrators since then: sly")));
    }

    void commandsMeanwhile()
    {
        AdminTermsBench bench;

        bench.give("anna", 60);
        UPDRAFT_COMPARE(bench.change(Op::Admin, "anna"), std::string("applied unchanged")); // for good now
        bench.pass(hours(2));
        bench.look();
        REQUIRE((bench.pc.admin("anna") == Is::Yes && !bench.terms->any() && bench.terms->all()[0].end == "for-good"));
        UPDRAFT_COMPARE(bench.change(Op::NoAdmin, "anna"), std::string("applied "));
        bench.give("anna", 60);
        UPDRAFT_COMPARE(bench.change(Op::NoAdmin, "anna"), std::string("applied "));
        REQUIRE((!bench.terms->any() && bench.terms->all().back().end == "command"));
        bench.give("anna", 60);
        UPDRAFT_COMPARE(bench.give("anna", 240), std::string("applied ")); // a new end, not a second time
        REQUIRE((bench.terms->left(*bench.terms->of("anna")) == hours(4) && bench.terms->all().size() == 3));
        UPDRAFT_COMPARE(bench.change(Op::Lock, "anna"), std::string("applied ")); // locked, and still ends
        REQUIRE(bench.terms->of("anna"));
        REQUIRE((bench.terms->endNow("anna") && !bench.terms->endNow("bob")));
        UPDRAFT_TRY(!bench.terms->any(), 5000);
        REQUIRE((bench.pc.admin("anna") == Is::No && bench.terms->all().back().end == "early"));
        bench.give("bob", 60);

        {
            const std::lock_guard guard(bench.pc.lock);

            bench.pc.all.erase("bob");
        }

        bench.pass(minutes(60));
        bench.look();
        UPDRAFT_COMPARE(bench.terms->all().back().end, std::string("account-gone"));
    }

    void onlyWhatIsLongerNeedsTheRight()
    {
        fleet::Command command;
        command.action = fleet::CommandAction::LocalAccount;

        const auto longer = [&](Op op, std::optional<int> m)
        {
            command.localAccount = { op, "anna", m };
            return command.unusuallyLong();
        };

        REQUIRE((!longer(Op::Admin, 60) && !longer(Op::Admin, 10080) && longer(Op::Admin, 10081) &&
                 longer(Op::Admin, 0) && longer(Op::Admin, {}) && !longer(Op::Lock, {}) && !longer(Op::NoAdmin, {})));
        command.action = fleet::CommandAction::Terminal;
        command.terminal.minutes = 480;
        REQUIRE(!command.unusuallyLong());
        command.terminal.minutes = 481;
        REQUIRE(command.unusuallyLong());

        fleet::AccountChange out;
        std::string why;

        const auto takes = [&](const char* json)
        {
            return fleet::AccountChange::read(*Json::parse(json), &out, &why);
        };

        REQUIRE((takes(R"({"do":"admin","name":"anna","minutes":60})") &&
                 out.describe() == "Make anna an administrator for 1 hour"));
        REQUIRE((takes(R"({"do":"admin","name":"anna","minutes":0})") &&
                 out.describe() == "Make anna an administrator for good"));
        REQUIRE((takes(R"({"do":"admin","name":"anna","minutes":525600})") &&
                 out.describe() == "Make anna an administrator for 365 days"));

        for (const char* bad :
             {
                 R"({"do":"admin","name":"anna"})", R"({"do":"admin","name":"anna","minutes":5})",
                 R"({"do":"admin","name":"anna","minutes":60.5})", R"({"do":"admin","name":"anna","minutes":-60})",
                 R"({"do":"admin","name":"anna","minutes":"60"})",
                 R"({"do":"admin","name":"anna","minutes":99999999999})", R"({"do":"lock","name":"anna","minutes":60})"
             })
        {
            REQUIRE_MESSAGE(!takes(bad), bad);
        }
    }
};

UPDRAFT_CASE(TstAdminTerms, itIsWrittenDownFirstAndEnds)
UPDRAFT_CASE(TstAdminTerms, whoHasTheRightsAlreadyKeepsThem)
UPDRAFT_CASE(TstAdminTerms, theClockAndRestartsGainNothing)
UPDRAFT_CASE(TstAdminTerms, aCrashWhileGivingTakesItBack)
UPDRAFT_CASE(TstAdminTerms, whatCanNotBeTakenBackIsTriedAgainAndSaid)
UPDRAFT_CASE(TstAdminTerms, whereNobodyAdministeredNobodyDoesAfterwards)
UPDRAFT_CASE(TstAdminTerms, newAdministratorsAreNamed)
UPDRAFT_CASE(TstAdminTerms, commandsMeanwhile)
UPDRAFT_CASE(TstAdminTerms, onlyWhatIsLongerNeedsTheRight)
