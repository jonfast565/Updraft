// +--------------------------------------------------------------------------------------------------+
// | File:        Wait.h                                                                              |
// | Description: Waiting while the event loop the suite runs on does its work, with QtTest's timing: |
// |              wait() is QTest::qWait (process events, then sleep up to 10 ms, until the time is   |
// |              up), until() is the QTRY_* loop (check, process once, then 50 ms steps), waitFor()  |
// |              is QTest::qWaitFor (check after every round of events).                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <doctest/doctest.h>

#include <chrono>
#include <cmath>
#include <cstring>
#include <functional>

namespace updraft::test
{

// Waiting while the event loop the suite runs on does its work, with QtTest's timing: wait() is QTest::qWait (process
// events, then sleep up to 10 ms, until the time is up), until() is the QTRY_* loop (check, process once, then 50 ms
// steps), waitFor() is QTest::qWaitFor (check after every round of events). The main installs the pump that
// processes one round of events for at most the given time (QtPump for a Qt event loop).
class Wait
{
public:
    using Pump = std::function<void(std::chrono::milliseconds maxTime)>;
    static void setPump(Pump pump);
    static void pump(std::chrono::milliseconds maxTime);
    static void wait(int ms);
    static bool until(const std::function<bool()>& done, int timeoutMs = 5000);
    static bool waitFor(const std::function<bool()>& done, int timeoutMs = 5000);

private:
    static Wait::Pump& pumpFn();
};

} // namespace updraft::test
