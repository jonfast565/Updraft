// Messages as the person at the machine gets them: a real agent, its socket, the notification, the menu item and the
// window. UPDRAFT_SCREENSHOTS=<dir> saves the window in light and dark mode.
#include "../support/QuickLook.h"
#include "Rig.h"
#include "support/Test.h"
#include "support/TestUtil.h"
#include "support/Wait.h"

#include <QApplication>

using namespace updraft;
using updraft::test::QuickLook;

class TstMessagesUi
{
public:
    void anOrdinaryOneIsANotificationAndStaysToBeRead()
    {
        Rig r;
        REQUIRE(!r.messages->menuAction()->isVisible());
        r.send("cmd-1", "Printer moved", "It is on the 2nd floor now.");
        UPDRAFT_TRY(r.sink.titles.size() == 1, 5000);
        UPDRAFT_COMPARE(r.sink.titles.first(), QString("Alex: Printer moved"));
        REQUIRE(!r.messages->notice());
        UPDRAFT_TRY(r.waiting() == 0, 5000); // the agent knows
        test::Wait::wait(500);
        UPDRAFT_COMPARE(r.sink.titles.size(), 1);
        UPDRAFT_COMPARE(r.messages->menuAction()->text(), QString("Read message"));
        r.messages->menuAction()->trigger();
        REQUIRE(r.messages->notice());
        UPDRAFT_COMPARE(r.messages->notice()->headline(), QString("Printer moved"));
        REQUIRE(QuickLook::click(r.messages->notice()->window(), "close"));
        UPDRAFT_TRY(!r.messages->notice(), 5000);
        REQUIRE(!r.messages->menuAction()->isVisible());
    }

    // Muted, it was not shown, and the fleet does not hear that it was; urgent ones come whatever is muted, one after
    // the other.
    void mutedOnesWaitAndUrgentOnesDoNot()
    {
        Rig r;
        r.notifier->setMuted(true);
        r.send("cmd-1", "Lunch", "At noon");
        UPDRAFT_TRY(r.messages->menuAction()->isVisible(), 5000);
        test::Wait::wait(500);
        REQUIRE(r.sink.titles.isEmpty());
        UPDRAFT_COMPARE(r.waiting(), std::size_t(1));
        r.send("cmd-2", "Save your work", "The power goes off at 15:00.\nLeave your computer on.", true);
        UPDRAFT_TRY(r.messages->notice() != nullptr, 5000);
        UPDRAFT_TRY(r.waiting() == 1, 5000);
        r.send("cmd-3", "<b>Fire drill</b>", "Leave the building <now>.", true);
        QuickLook::settle();
        UPDRAFT_COMPARE(QuickLook::unnamed(r.messages->notice()->window()), QString());
        REQUIRE(r.messages->notice()->from().startsWith("From Alex, "));
        QuickLook::snapBoth(r.messages->notice()->window(), "message-1-urgent");
        REQUIRE(QuickLook::click(r.messages->notice()->window(), "close"));
        UPDRAFT_TRY(r.messages->notice() && r.messages->notice()->headline() == "<b>Fire drill</b>", 5000);
        QuickLook::settle();
        const QQuickItem* title = QuickLook::item(r.messages->notice()->window(), "headline");
        REQUIRE(title);
        UPDRAFT_COMPARE(title->property("text").toString(), QString("<b>Fire drill</b>")); // as text
        REQUIRE(QuickLook::click(r.messages->notice()->window(), "close"));
        UPDRAFT_TRY(!r.messages->notice(), 5000);
        UPDRAFT_COMPARE(r.waiting(), std::size_t(1)); // the muted one, until it is opened
        r.messages->menuAction()->trigger();
        UPDRAFT_TRY(r.waiting() == 0, 5000);
    }

    void oneThatRanOutBeforeAnybodySawItGoes()
    {
        Rig r;
        r.notifier->setMuted(true);
        r.send("cmd-1", "Lunch", "At noon");
        UPDRAFT_TRY(r.messages->menuAction()->isVisible(), 5000);
        const auto clock = []
        {
            return base::Time::now() + std::chrono::hours(2);
        };

        r.service->engine().setClock(clock);
        r.keeper().look();
        UPDRAFT_TRY(!r.messages->menuAction()->isVisible(), 5000);
    }
};

UPDRAFT_CASE(TstMessagesUi, anOrdinaryOneIsANotificationAndStaysToBeRead)
UPDRAFT_CASE(TstMessagesUi, mutedOnesWaitAndUrgentOnesDoNot)
UPDRAFT_CASE(TstMessagesUi, oneThatRanOutBeforeAnybodySawItGoes)
