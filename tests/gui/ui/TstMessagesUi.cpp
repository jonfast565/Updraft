// Messages as the person at the machine gets them: a real agent, its socket, the notification, the menu item and the
// window. UPDRAFT_SCREENSHOTS=<dir> saves the window in light and dark mode.
#include "../support/QuickLook.h"
#include "Rig.h"
#include "support/Test.h"
#include "support/TestUtil.h"
#include "support/Wait.h"
#include "updraft/agent/MessageKeeper.h"

#include <QApplication>

using namespace updraft;
using updraft::test::QuickLook;

class TstMessagesUi
{
public:
    void anOrdinaryOneIsANotificationAndStaysToBeRead()
    {
        Rig rig;

        REQUIRE(!rig.messages->menuAction()->isVisible());
        rig.send("cmd-1", "Printer moved", "It is on the 2nd floor now.");
        UPDRAFT_TRY(rig.sink.titles.size() == 1, 5000);
        UPDRAFT_COMPARE(rig.sink.titles.first(), QString("Alex: Printer moved"));
        REQUIRE(!rig.messages->notice());
        UPDRAFT_TRY(rig.waiting() == 0, 5000); // the agent knows
        test::Wait::wait(500);
        UPDRAFT_COMPARE(rig.sink.titles.size(), 1);
        UPDRAFT_COMPARE(rig.messages->menuAction()->text(), QString("Read message"));
        rig.messages->menuAction()->trigger();
        REQUIRE(rig.messages->notice());
        UPDRAFT_COMPARE(rig.messages->notice()->headline(), QString("Printer moved"));
        REQUIRE(QuickLook::click(rig.messages->notice()->window(), "close"));
        UPDRAFT_TRY(!rig.messages->notice(), 5000);
        REQUIRE(!rig.messages->menuAction()->isVisible());
    }

    // Muted, it was not shown, and the fleet does not hear that it was; urgent ones come whatever is muted, one after
    // the other.
    void mutedOnesWaitAndUrgentOnesDoNot()
    {
        Rig rig;

        rig.notifier->setMuted(true);
        rig.send("cmd-1", "Lunch", "At noon");
        UPDRAFT_TRY(rig.messages->menuAction()->isVisible(), 5000);
        test::Wait::wait(500);
        REQUIRE(rig.sink.titles.isEmpty());
        UPDRAFT_COMPARE(rig.waiting(), std::size_t(1));
        rig.send("cmd-2", "Save your work", "The power goes off at 15:00.\nLeave your computer on.", true);
        UPDRAFT_TRY(rig.messages->notice() != nullptr, 5000);
        UPDRAFT_TRY(rig.waiting() == 1, 5000);
        rig.send("cmd-3", "<b>Fire drill</b>", "Leave the building <now>.", true);
        QuickLook::settle();
        UPDRAFT_COMPARE(QuickLook::unnamed(rig.messages->notice()->window()), QString());
        REQUIRE(rig.messages->notice()->from().startsWith("From Alex, "));
        QuickLook::snapBoth(rig.messages->notice()->window(), "message-1-urgent");
        REQUIRE(QuickLook::click(rig.messages->notice()->window(), "close"));
        UPDRAFT_TRY(rig.messages->notice() && rig.messages->notice()->headline() == "<b>Fire drill</b>", 5000);
        QuickLook::settle();

        const QQuickItem* title = QuickLook::item(rig.messages->notice()->window(), "headline");

        REQUIRE(title);
        UPDRAFT_COMPARE(title->property("text").toString(), QString("<b>Fire drill</b>")); // as text
        REQUIRE(QuickLook::click(rig.messages->notice()->window(), "close"));
        UPDRAFT_TRY(!rig.messages->notice(), 5000);
        UPDRAFT_COMPARE(rig.waiting(), std::size_t(1)); // the muted one, until it is opened
        rig.messages->menuAction()->trigger();
        UPDRAFT_TRY(rig.waiting() == 0, 5000);
    }

    void oneThatRanOutBeforeAnybodySawItGoes()
    {
        Rig rig;

        rig.notifier->setMuted(true);
        rig.send("cmd-1", "Lunch", "At noon");
        UPDRAFT_TRY(rig.messages->menuAction()->isVisible(), 5000);

        const auto clock = []
        {
            return base::Time::now() + std::chrono::hours(2);
        };

        rig.service->engine().setClock(clock);
        rig.keeper().look();
        UPDRAFT_TRY(!rig.messages->menuAction()->isVisible(), 5000);
    }
};

UPDRAFT_CASE(TstMessagesUi, anOrdinaryOneIsANotificationAndStaysToBeRead)
UPDRAFT_CASE(TstMessagesUi, mutedOnesWaitAndUrgentOnesDoNot)
UPDRAFT_CASE(TstMessagesUi, oneThatRanOutBeforeAnybodySawItGoes)
