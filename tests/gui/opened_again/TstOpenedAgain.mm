// What macOS sends a running app that is opened again.
#include "../support/QtTestUtil.h"
#include "support/Test.h"
#include "updraft/ui_style/OpenedAgain.h"

#include <QCoreApplication>

#include <memory>

#import <AppKit/AppKit.h>

using namespace updraft;

class TstOpenedAgain
{
public:
    static void open()
    {
        NSAppleEventDescriptor* event =
            [NSAppleEventDescriptor appleEventWithEventClass:kCoreEventClass
                                                     eventID:kAEReopenApplication
                                            targetDescriptor:NSAppleEventDescriptor.currentProcessDescriptor
                                                    returnID:kAutoGenerateReturnID
                                               transactionID:kAnyTransactionID];

        [event sendEventWithOptions:NSAppleEventSendNoReply timeout:5 error:nil];
        test::Wait::wait(50);
    }

    void theWindowIsAskedForEachTimeAndNotAfterItIsGone()
    {
        int asked = 0;

        const auto count = [&asked]
        {
            ++asked;
        };

        auto window = std::make_unique<QObject>();

        ui_style::OpenedAgain::tell(window.get(), count);
        test::Wait::wait(50);
        UPDRAFT_COMPARE(asked, 0);
        open();
        UPDRAFT_COMPARE(asked, 1);
        open();
        UPDRAFT_COMPARE(asked, 2);
        window.reset();
        open();
        UPDRAFT_COMPARE(asked, 2);
    }
};

UPDRAFT_CASE(TstOpenedAgain, theWindowIsAskedForEachTimeAndNotAfterItIsGone)
