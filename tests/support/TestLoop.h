// +--------------------------------------------------------------------------------------------------+
// | File:        TestLoop.h                                                                          |
// | Description: The one event loop of a suite, which the test's waits keep running.                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
// The suite's event loop: one io::EventLoop for the std helpers (downloads, the agent engine, curl) on the test
// thread. install() (done by the first loop()) makes the harness's waits (Wait::wait / until, Spy::wait, UPDRAFT_TRY*)
// run it, as QTest's waits ran Qt's loop.
#include "Wait.h"

#include "updraft/io/EventLoop.h"

#include <chrono>

namespace updraft::test
{

class TestLoop
{
public:
    // The loop; the first use also makes the harness's waits run it.
    static io::EventLoop& loop()
    {
        static io::EventLoop instance;

        install();
        return instance;
    }

    static void install()
    {
        static const bool once = []
        {
            const auto pump = [](std::chrono::milliseconds maxTime)
            {
                runFor(maxTime);
            };

            Wait::setPump(pump);
            return true;
        }();

        (void)once;
    }

    // Runs the loop for up to `maxTime` (0: what is ready now).
    static void runFor(std::chrono::milliseconds maxTime)
    {
        io::EventLoop& eventLoop = loop();

        const auto callback = [&eventLoop]
        {
            eventLoop.stop();
        };

        const auto timer = eventLoop.after(maxTime, callback);

        eventLoop.run();
        eventLoop.cancel(timer);
    }
};

} // namespace updraft::test
