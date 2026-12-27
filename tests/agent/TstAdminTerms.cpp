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
        AdminTermsBench b;
        std::string before;
        b.pc.asks = [&]
        {
            if (before.empty())
            {
                before = b.saved;
            }
        };

        UPDRAFT_COMPARE(b.give("anna", 60), std::string("applied "));
        REQUIRE_MESSAGE((Text::contains(before, "anna") && Text::contains(before, "giving")),
                        before); // before the tool ran
        REQUIRE((b.pc.admin("anna") == Is::Yes && b.terms->of("anna") &&
                 b.terms->left(*b.terms->of("anna")) == minutes(60)));
        UPDRAFT_COMPARE(b.history.back(),
                        std::string("anna is an administrator for 1 hour, as allowed beforehand: a printer"));
        b.pass(minutes(59));
        b.look();
        REQUIRE((b.pc.admin("anna") == Is::Yes && b.terms->left(*b.terms->of("anna")) == minutes(1)));
        b.pass(minutes(1));
        b.look();
        REQUIRE((b.pc.admin("anna") == Is::No && !b.terms->any()));
        const auto all = b.terms->all();
        REQUIRE((all.size() == 1 && all[0].state == State::Ended && all[0].end == "time" && all[0].added.empty()));
        REQUIRE(AdminTerm::read(all[0].toJson()) == all[0]);
        b.start();
        UPDRAFT_COMPARE(b.terms->all().size(), std::size_t(1)); // the fleet may not have heard yet
    }

    void whoHasTheRightsAlreadyKeepsThem()
    {
        AdminTermsBench b;
        UPDRAFT_COMPARE(b.give("admin", 60), std::string("applied unchanged"));
        REQUIRE((!b.terms->any() && b.saved.empty() && b.pc.did.empty()));
        b.pc.put("odd", Is::Yes, Is::Unknown);
        UPDRAFT_COMPARE(b.give("odd", 60), std::string("refused admin-unknown"));
        UPDRAFT_COMPARE(b.give("root", 60), std::string("refused system-account"));
        UPDRAFT_COMPARE(b.give("nobody", 60), std::string("refused no-account"));
        b.pc.put("off", Is::No, Is::No);
        UPDRAFT_COMPARE(b.give("off", 60), std::string("refused account-locked"));
        REQUIRE(b.saved.empty());
    }

    void theClockAndRestartsGainNothing()
    {
        AdminTermsBench b;
        b.give("anna", 60);
        b.pass(minutes(30));
        b.look();
        b.now -= hours(24 * 30); // the clock is set back
        b.look();
        REQUIRE(b.terms->left(*b.terms->of("anna")) == minutes(30));
        b.boot = { "two", 60000 }; // and the machine starts again
        b.start();
        REQUIRE(b.terms->of("anna"));
        REQUIRE(b.terms->left(*b.terms->of("anna")) == minutes(29)); // the minute it runs counts too
        b.boot.uptimeMs += 29 * 60000;
        b.look();
        REQUIRE(b.pc.admin("anna") == Is::No);

        b.give("bob", 60);
        b.now += hours(2); // set forward, or the machine slept: over
        b.look();
        REQUIRE(b.pc.admin("bob") == Is::No);
        b.give("bob", 60);
        b.boot.uptimeMs += 61 * 60000; // no agent ran while the time went by
        b.now += minutes(61);
        b.start();
        test::Wait::wait(1300);
        REQUIRE(b.pc.admin("bob") == Is::No);
    }

    // Stopped between writing it down and giving, or right after giving: either way nobody was told that it worked.
    void aCrashWhileGivingTakesItBack()
    {
        for (const bool given : { false, true })
        {
            AdminTermsBench b;
            std::string half;
            b.pc.asks = [&]
            {
                if (half.empty())
                {
                    half = b.saved;
                }
            };

            b.give("anna", 60);
            b.pc.asks = {};
            b.pc.put("anna", Is::Yes, given ? Is::Yes : Is::No);
            b.saved = half;
            b.start();
            test::Wait::wait(1300);
            REQUIRE((b.pc.admin("anna") == Is::No && !b.terms->any()));
            UPDRAFT_COMPARE(b.terms->all()[0].end, std::string("interrupted"));
        }
    }

    void whatCanNotBeTakenBackIsTriedAgainAndSaid()
    {
        AdminTermsBench b;
        b.give("anna", 60);
        b.pc.put("admin", Is::No, Is::Yes); // anna locked everybody else out
        b.pass(minutes(60));
        b.look();
        REQUIRE((b.pc.admin("anna") == Is::Yes && b.terms->of("anna")->state == State::Kept &&
                 b.terms->of("anna")->trouble == "last-admin"));
        REQUIRE(Text::contains(b.history.back(), "could not be taken back (last-admin)"));
        const std::size_t said = b.history.size();
        b.pass(minutes(2));
        b.look();
        UPDRAFT_COMPARE(b.history.size(), said); // once is enough
        b.start();                               // and a restart forgets none of it
        UPDRAFT_COMPARE(b.terms->of("anna")->trouble, std::string("last-admin"));
        b.pc.put("admin", Is::Yes, Is::Yes);
        b.pc.broken = "permission";
        b.pass(minutes(2));
        b.look();
        UPDRAFT_COMPARE(b.terms->of("anna")->trouble, std::string("permission"));
        b.pc.broken.clear();
        b.look();
        REQUIRE(b.pc.admin("anna") == Is::Yes); // not every moment
        b.pass(minutes(2));
        b.look();
        REQUIRE((b.pc.admin("anna") == Is::No && b.terms->all()[0].trouble.empty()));
    }

    void whereNobodyAdministeredNobodyDoesAfterwards()
    {
        AdminTermsBench b;
        b.pc.put("admin", Is::No, Is::Yes);
        b.give("anna", 15);
        b.pass(minutes(15));
        b.look();
        REQUIRE(b.pc.admin("anna") == Is::No);
    }

    void newAdministratorsAreNamed()
    {
        AdminTermsBench b;
        b.give("anna", 60);
        b.pc.put("sly", Is::Yes, Is::Yes);                                    // made with anna's rights
        UPDRAFT_COMPARE(b.change(Op::Admin, "bob"), std::string("applied ")); // and one the fleet made
        b.pass(minutes(60));
        b.look();
        const auto t = b.terms->all()[0];
        REQUIRE((t.added == std::vector<std::string>{ "sly" } &&
                 Text::contains(b.history.back(), "new administrators since then: sly")));
    }

    void commandsMeanwhile()
    {
        AdminTermsBench b;
        b.give("anna", 60);
        UPDRAFT_COMPARE(b.change(Op::Admin, "anna"), std::string("applied unchanged")); // for good now
        b.pass(hours(2));
        b.look();
        REQUIRE((b.pc.admin("anna") == Is::Yes && !b.terms->any() && b.terms->all()[0].end == "for-good"));
        UPDRAFT_COMPARE(b.change(Op::NoAdmin, "anna"), std::string("applied "));
        b.give("anna", 60);
        UPDRAFT_COMPARE(b.change(Op::NoAdmin, "anna"), std::string("applied "));
        REQUIRE((!b.terms->any() && b.terms->all().back().end == "command"));
        b.give("anna", 60);
        UPDRAFT_COMPARE(b.give("anna", 240), std::string("applied ")); // a new end, not a second time
        REQUIRE((b.terms->left(*b.terms->of("anna")) == hours(4) && b.terms->all().size() == 3));
        UPDRAFT_COMPARE(b.change(Op::Lock, "anna"), std::string("applied ")); // locked, and still ends
        REQUIRE(b.terms->of("anna"));
        REQUIRE((b.terms->endNow("anna") && !b.terms->endNow("bob")));
        UPDRAFT_TRY(!b.terms->any(), 5000);
        REQUIRE((b.pc.admin("anna") == Is::No && b.terms->all().back().end == "early"));
        b.give("bob", 60);

        {
            const std::lock_guard l(b.pc.lock);
            b.pc.all.erase("bob");
        }

        b.pass(minutes(60));
        b.look();
        UPDRAFT_COMPARE(b.terms->all().back().end, std::string("account-gone"));
    }

    void onlyWhatIsLongerNeedsTheRight()
    {
        fleet::Command c;
        c.action = fleet::CommandAction::LocalAccount;
        const auto longer = [&](Op op, std::optional<int> m)
        {
            c.localAccount = { op, "anna", m };
            return c.unusuallyLong();
        };

        REQUIRE((!longer(Op::Admin, 60) && !longer(Op::Admin, 10080) && longer(Op::Admin, 10081) &&
                 longer(Op::Admin, 0) && longer(Op::Admin, {}) && !longer(Op::Lock, {}) && !longer(Op::NoAdmin, {})));
        c.action = fleet::CommandAction::Terminal;
        c.terminal.minutes = 480;
        REQUIRE(!c.unusuallyLong());
        c.terminal.minutes = 481;
        REQUIRE(c.unusuallyLong());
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
