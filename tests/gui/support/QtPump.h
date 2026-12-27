#pragma once
// Waits in a suite on a Qt event loop (Wait::until / wait, UPDRAFT_TRY*) process that loop's events and deferred
// deletes, as QTest::qWait does. The Qt test mains install it; a suite with its own main() calls install() itself.
#include "Test.h"

#include <QCoreApplication>

namespace updraft::test
{

class QtPump
{
public:
    static void install()
    {
        Wait::setPump(
            [](std::chrono::milliseconds maxTime)
            {
                if (maxTime.count() > 0)
                {
                    QCoreApplication::processEvents(QEventLoop::AllEvents, int(maxTime.count()));
                }
                else
                {
                    QCoreApplication::processEvents(QEventLoop::AllEvents);
                }

                QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
            });
    }
};

} // namespace updraft::test
