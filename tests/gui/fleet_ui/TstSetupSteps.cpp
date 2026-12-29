// What a fleet still needs, for whom, and in which order. No window.
#include "support/Test.h"
#include "updraft/fleet_ui/SetupSteps.h"
#include "updraft/help/HelpPages.h"

using namespace updraft;
using fleet_ui::SetupSteps;

class TstSetupSteps
{
public:
    using State = SetupSteps::State;

    static QStringList open(const SetupSteps::Facts& facts)
    {
        SetupSteps steps;
        QStringList keys;

        steps.put(facts);

        for (const QVariantMap& row : steps.rows()->rows())
        {
            keys << row.value("key").toString() + (row.value("done").toBool() ? QString("+") : QString()) +
                        (row.value("line").toString().isEmpty() ? QString() : QString("?"));
        }

        return keys;
    }

    static SetupSteps::Facts fresh()
    {
        return
        {
            .mayAdd = true,
            .admin = true,
            .root = true,
            .key = true,
            .machines = 0,
            .factor = State::Open,
            .server = State::Open,
            .package = State::Open
        };
    }

    void anAdminOfANewFleet()
    {
        UPDRAFT_COMPARE(open(fresh()), QStringList({ "fleet+", "keys+", "factor", "server?", "machine", "package" }));
    }

    void whatHasToComeFirst()
    {
        SetupSteps::Facts facts = fresh();

        facts.root = facts.key = false;

        UPDRAFT_COMPARE(open(facts), QStringList({ "fleet", "keys", "factor", "server?", "machine?", "package?" }));

        SetupSteps steps;

        steps.put(facts);
        UPDRAFT_COMPARE(steps.first("server"), QString("fleet"));
        UPDRAFT_COMPARE(steps.first("package"), QString("keys"));
        UPDRAFT_COMPARE(steps.first("factor"), QString("factor"));
        facts.root = facts.key = true;
        steps.put(facts);
        UPDRAFT_COMPARE(steps.first("server"), QString("factor"));
        facts.factor = State::Unknown; // signed in through the company, which is asked for it
        steps.put(facts);
        UPDRAFT_COMPARE(steps.first("server"), QString("server"));
    }

    void withMachinesOnlyWhatIsLeft()
    {
        SetupSteps::Facts facts = fresh();

        facts.machines = 3;

        UPDRAFT_COMPARE(open(facts), QStringList({ "factor", "server?", "package" }));
        facts.server = State::Unknown; // people approve everything
        facts.factor = State::Done;
        UPDRAFT_COMPARE(open(facts), QStringList({ "package" }));
        facts.package = State::Done;
        CHECK(open(facts).isEmpty());
    }

    void othersSeeOnlyTheirs()
    {
        SetupSteps::Facts facts = fresh();

        facts.admin = false;

        UPDRAFT_COMPARE(open(facts), QStringList({ "fleet+", "keys+", "machine" }));
        facts.machines = 1;
        facts.key = false;
        CHECK(open(facts).isEmpty());
        facts.mayAdd = false;
        facts.machines = 0;
        CHECK(open(facts).isEmpty());
        CHECK(open({}).isEmpty()); // nobody is signed in
    }

    void hiddenAndBack()
    {
        SetupSteps steps;

        steps.hide(true);
        CHECK((!steps.shown() && !steps.hidden())); // nothing to show either way
        steps.put(fresh());
        CHECK((!steps.shown() && steps.hidden()));
        steps.hide(false);
        CHECK((steps.shown() && !steps.hidden()));
    }
};

UPDRAFT_CASE(TstSetupSteps, anAdminOfANewFleet)
UPDRAFT_CASE(TstSetupSteps, whatHasToComeFirst)
UPDRAFT_CASE(TstSetupSteps, withMachinesOnlyWhatIsLeft)
UPDRAFT_CASE(TstSetupSteps, othersSeeOnlyTheirs)
UPDRAFT_CASE(TstSetupSteps, hiddenAndBack)
