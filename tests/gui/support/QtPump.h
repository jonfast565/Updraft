// +--------------------------------------------------------------------------------------------------+
// | File:        QtPump.h                                                                            |
// | Description: Lets the tests' waits process Qt events and deferred deletes.                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
// Waits in a suite on a Qt event loop (Wait::until / wait, UPDRAFT_TRY*) process that loop's events and deferred
// deletes, as QTest::qWait does. The Qt test mains install it; a suite with its own main() calls install() itself.
#include "support/Wait.h"

#include <QCoreApplication>

namespace updraft::test
{

class QtPump
{
public:
    static void install()
    {
        const auto pump = [](std::chrono::milliseconds maxTime)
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
        };

        Wait::setPump(pump);
    }
};

} // namespace updraft::test
