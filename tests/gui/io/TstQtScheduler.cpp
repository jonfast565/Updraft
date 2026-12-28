// The io adapters on the Qt loop. io::HttpClient: Qt's QNetworkAccessManager (io::QtNetwork) and curl on io::QtReactor,
// which is what a Qt application gets when it asks for curl; the cases are tests/io/HttpClientCases.h. io::QtScheduler:
// timers, posts and tasks.
#include "support/Test.h"
#include "updraft/io/QtScheduler.h"
#include "updraft/io/Sleep.h"
#include "updraft/io/Task.h"
#include "updraft/io/Timer.h"

namespace
{

using namespace updraft::io;
using namespace std::chrono_literals;

Task<int> sleepThen(Scheduler& s, std::chrono::milliseconds d, int v, std::string* trace)
{
    co_await Sleep(s, d);
    *trace += std::to_string(v);
    co_return v;
}

Task<int> sum(Scheduler& s, std::string* trace)
{
    const int currentSleepThen = co_await sleepThen(s, 20ms, 1, trace);
    const int otherSleepThen = co_await sleepThen(s, 5ms, 2, trace);

    co_return currentSleepThen + otherSleepThen;
}

}

class TstQtScheduler
{
public:
    void qtSchedulerRunsTimersAndPostsAndCancels()
    {
        QtScheduler scheduler;
        std::string order;

        const auto callback = [&]
        {
            order += 'b';
        };

        scheduler.after(20ms, callback);

        const auto addDropped = [&]
        {
            order += 'x';
        };

        const auto dropped = scheduler.after(10ms, addDropped);

        const auto path = [&]
        {
            order += 'a';
        };

        scheduler.post(path);
        scheduler.cancel(dropped);
        scheduler.cancel(dropped); // twice is harmless
        UPDRAFT_TRY_COMPARE(order, std::string("ab"), 2000);

        std::string trace;
        Task<int> task = sum(scheduler, &trace);
        bool ended = false;

        const auto err = [&]
        {
            ended = true;
        };

        task.start(err);
        UPDRAFT_TRY(ended, 2000);
        UPDRAFT_COMPARE(task.result(), 3);
    }

    void qtSchedulerDropsTimersWhenDestroyed()
    {
        bool ran = false;

        {
            QtScheduler scheduler;

            const auto callback = [&]
            {
                ran = true;
            };

            scheduler.after(5ms, callback);

            const auto path = [&]
            {
                ran = true;
            };

            scheduler.post(path);
        }

        ::updraft::test::Wait::wait(30);
        REQUIRE(!ran);
    }
};

UPDRAFT_CASE(TstQtScheduler, qtSchedulerRunsTimersAndPostsAndCancels)
UPDRAFT_CASE(TstQtScheduler, qtSchedulerDropsTimersWhenDestroyed)
