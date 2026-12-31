#include "support/Test.h"
#include "updraft/base/ThreadHandle.h"

#include <atomic>
#include <chrono>
#include <thread>

using updraft::base::ThreadHandle;
using namespace std::chrono_literals;

// A thread that others manage: started, asked to stop and waited for through its handle.
class TstThreadHandle
{
public:
    void aSleepingThreadStopsAtOnce()
    {
        ThreadHandle thread;
        std::atomic<bool> toldToStop{ false };

        const auto work = [&]
        {
            toldToStop = !thread.sleepFor(1h);
        };

        const auto began = std::chrono::steady_clock::now();

        thread.start(work);
        REQUIRE(thread.started());
        thread.stop();
        REQUIRE(toldToStop);
        REQUIRE(!thread.started());
        REQUIRE(std::chrono::steady_clock::now() - began < 1min);
    }

    // The next one waits for the one before, and doesn't take over that somebody asked that one to stop.
    void theNextOneWaitsForTheLast()
    {
        ThreadHandle thread;
        std::atomic<int> done{ 0 };
        std::atomic<int> before{ -1 };
        std::atomic<bool> stopping{ true };

        const auto first = [&]
        {
            thread.sleepFor(20ms);
            ++done;
        };

        const auto second = [&]
        {
            before = done.load();
            stopping = thread.stopping().load();
        };

        thread.start(first);
        thread.askToStop();
        thread.start(second);
        thread.wait();
        REQUIRE(before == 1);
        REQUIRE(!stopping);
    }

    void itDoesNotWaitForItself()
    {
        ThreadHandle thread;
        std::atomic<bool> current{ false };

        const auto work = [&]
        {
            current = thread.isCurrent();
            thread.stop();
        };

        thread.start(work);
        thread.wait();
        REQUIRE(current);
        REQUIRE(!thread.isCurrent());
    }

    // What wakes it is not lost when it comes too early.
    void aWakeUpIsKept()
    {
        ThreadHandle thread;
        std::atomic<bool> goesOn{ false };

        const auto work = [&]
        {
            goesOn = thread.waitForWake(1h);
            thread.waitForWake(1h);
        };

        thread.wakeUp();
        thread.start(work);

        while (!goesOn)
        {
            std::this_thread::sleep_for(1ms);
        }

        thread.stop();
        REQUIRE(!thread.started());
    }

    // One thread starts it while others wait for it: each of them returns only when the work is done.
    void manyWaitForOneThatIsJustStarted()
    {
        for (int i = 0; i < 50; ++i)
        {
            ThreadHandle thread;
            std::atomic<bool> hasBegun{ false };
            std::atomic<bool> isDone{ false };
            std::atomic<int> early{ 0 };

            const auto work = [&]
            {
                hasBegun = true;
                std::this_thread::sleep_for(1ms);
                isDone = true;
            };

            const auto waiting = [&]
            {
                while (!hasBegun)
                {
                    std::this_thread::yield();
                }

                thread.wait();
                early += isDone ? 0 : 1;
            };

            ThreadHandle one;
            ThreadHandle other;

            one.start(waiting);
            other.start(waiting);
            thread.start(work);
            one.wait();
            other.wait();
            REQUIRE(early == 0);
            REQUIRE(!thread.started());
        }
    }

    void withoutAThreadNothingHappens()
    {
        ThreadHandle thread;

        thread.wait();
        thread.stop();
        thread.letGo();
        REQUIRE(!thread.started());
        REQUIRE(!thread.sleepFor(1h)); // it was asked to stop
    }
};

UPDRAFT_CASE(TstThreadHandle, aSleepingThreadStopsAtOnce)
UPDRAFT_CASE(TstThreadHandle, theNextOneWaitsForTheLast)
UPDRAFT_CASE(TstThreadHandle, itDoesNotWaitForItself)
UPDRAFT_CASE(TstThreadHandle, aWakeUpIsKept)
UPDRAFT_CASE(TstThreadHandle, manyWaitForOneThatIsJustStarted)
UPDRAFT_CASE(TstThreadHandle, withoutAThreadNothingHappens)
