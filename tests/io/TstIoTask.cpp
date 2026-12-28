#include "FakeHttp.h"
#include "support/Test.h"
#include "updraft/io/EventLoop.h"
#include "updraft/io/Fetch.h"
#include "updraft/io/FetchResult.h"
#include "updraft/io/Sleep.h"
#include "updraft/io/Task.h"
#include "updraft/io/Timer.h"

#include <algorithm>
#include <stdexcept>
#include <string>

using namespace updraft::io;
using namespace std::chrono_literals;

namespace
{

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

Task<void> throwsAfter(Scheduler& s)
{
    co_await Sleep(s, 1ms);
    throw std::runtime_error("boom");
}

Task<std::string> catches(Scheduler& s)
{
    try
    {
        co_await throwsAfter(s);
    }
    catch (const std::exception& e)
    {
        co_return std::string("caught ") + e.what();
    }

    co_return "none";
}

Task<std::string> get(FakeHttp& http, Scheduler& s, std::string url, bool* after,
                      std::size_t cap = Fetch::kDefaultMaxBody)
{
    HttpRequest request;
    request.url = std::move(url);
    FetchResult res = co_await Fetch(http, s, request, cap);
    *after = true;

    co_return res.ok() ? std::to_string(res.response.status) + ":" + res.body : "error:" + res.error->message;
}

}

class TstIoTask
{
public:
    void tasksChainAndReturnValues()
    {
        EventLoop loop;
        std::string trace;
        Task<int> task = sum(loop, &trace);

        REQUIRE(!task.done()); // lazy: nothing runs before start()

        const auto err = [&]
        {
            loop.stop();
        };

        task.start(err);

        const auto callback = [&]
        {
            loop.stop();
        };

        loop.after(5s, callback);
        loop.run();
        REQUIRE(task.done());
        UPDRAFT_COMPARE(task.result(), 3);
        UPDRAFT_COMPARE(trace, std::string("12"));
    }

    void exceptionsReachTheAwaiter()
    {
        EventLoop loop;
        Task<std::string> task = catches(loop);

        const auto err = [&]
        {
            loop.stop();
        };

        task.start(err);
        loop.run();
        UPDRAFT_COMPARE(task.result(), std::string("caught boom"));

        Task<void> bare = throwsAfter(loop);

        const auto stopLoop = [&]
        {
            loop.stop();
        };

        bare.start(stopLoop);
        loop.run();
        REQUIRE_THROWS_AS(bare.result(), std::runtime_error);
    }

    // A restartable timer: restart moves it, stop and destruction disarm it, a repeating one keeps going until stopped
    // (also from inside its own callback).
    void timersRestartStopAndRepeat()
    {
        EventLoop loop;
        std::string trace;
        Timer once(loop);

        const auto callback = [&]
        {
            trace += "o";
        };

        once.setCallback(callback);
        once.start(50ms);
        once.start(5ms); // restarted: fires once, at the new time

        auto dropped = std::make_unique<Timer>(loop);

        const auto traceDropped = [&]
        {
            trace += "x";
        };

        dropped->setCallback(traceDropped);
        dropped->start(5ms);
        dropped.reset(); // destroyed while armed: never fires

        Timer stopped(loop);

        const auto traceStopped = [&]
        {
            trace += "s";
        };

        stopped.setCallback(traceStopped);
        stopped.start(5ms);
        stopped.stop();
        REQUIRE(!stopped.isActive());

        Timer repeat(loop);
        int n = 0;

        repeat.setRepeating(true);

        const auto traceRepeat = [&]
        {
            trace += "r";

            if (++n == 3)
            {
                repeat.stop();
            }
        };

        repeat.setCallback(traceRepeat);
        repeat.start(2ms);

        const auto stopLoop = [&]
        {
            loop.stop();
        };

        loop.after(200ms, stopLoop);
        loop.run();
        std::ranges::sort(trace);
        UPDRAFT_COMPARE(trace, std::string("orrr"));
        REQUIRE((!repeat.isActive() && !once.isActive()));
    }

    // Destroying a suspended task (here two levels deep) cancels its timer: nothing runs later, nothing dangles.
    void destroyingASleepingTaskCancelsItsTimer()
    {
        EventLoop loop;
        std::string trace;
        auto t = std::make_unique<Task<int>>(sum(loop, &trace));

        t->start();

        const auto callback = [&]
        {
            t.reset();
        };

        loop.after(2ms, callback);

        const auto stopLoop = [&]
        {
            loop.stop();
        };

        loop.after(60ms, stopLoop);
        loop.run();
        UPDRAFT_COMPARE(trace, std::string());
    }

    // The start() callback may destroy the task that just ended.
    void whenDoneMayDestroyTheTask()
    {
        EventLoop loop;
        std::string trace;
        auto t = std::make_unique<Task<int>>(sleepThen(loop, 1ms, 7, &trace));
        int value = 0;

        const auto err = [&]
        {
            value = t->result();
            t.reset();
            loop.stop();
        };

        t->start(err);
        loop.run();
        UPDRAFT_COMPARE(value, 7);
        REQUIRE(!t);
    }

    void fetchResumesFromTheSchedulerWithTheBody()
    {
        EventLoop loop;
        FakeHttp http;
        bool after = false;
        Task<std::string> task = get(http, loop, "https://example.com/a", &after);

        const auto err = [&]
        {
            loop.stop();
        };

        task.start(err);
        UPDRAFT_COMPARE(http.urls.size(), std::size_t(1));
        http.complete("hello");
        REQUIRE(!after); // not resumed inside the backend's callback
        loop.run();
        UPDRAFT_COMPARE(task.result(), std::string("200:hello"));
    }

    void fetchCapsTheBody()
    {
        EventLoop loop;
        FakeHttp http;
        bool after = false;
        Task<std::string> task = get(http, loop, "https://example.com/big", &after, 4);

        const auto err = [&]
        {
            loop.stop();
        };

        task.start(err);
        http.complete("too long");
        loop.run();
        REQUIRE(task.result().starts_with("error:the response is larger than 4"));
    }

    void destroyingAFetchingTaskAbortsTheCall()
    {
        EventLoop loop;
        FakeHttp http;
        bool after = false;
        auto text = std::make_unique<Task<std::string>>(get(http, loop, "https://example.com/slow", &after));

        text->start();

        const auto call = http.last;

        text.reset();
        REQUIRE(call->aborted);
        REQUIRE(!after);
    }

    // The call ended and its resume was posted, then the task went away before the loop ran it.
    void aResumePostedBeforeTheTaskWasDestroyedIsDropped()
    {
        EventLoop loop;
        FakeHttp http;
        bool after = false;
        auto text = std::make_unique<Task<std::string>>(get(http, loop, "https://example.com/x", &after));

        text->start();
        http.complete("late");
        text.reset();

        const auto callback = [&]
        {
            loop.stop();
        };

        loop.after(10ms, callback);
        loop.run();
        REQUIRE(!after);
        REQUIRE(!http.last->aborted); // it had finished: nothing to abort
    }
};

UPDRAFT_CASE(TstIoTask, tasksChainAndReturnValues)
UPDRAFT_CASE(TstIoTask, exceptionsReachTheAwaiter)
UPDRAFT_CASE(TstIoTask, timersRestartStopAndRepeat)
UPDRAFT_CASE(TstIoTask, destroyingASleepingTaskCancelsItsTimer)
UPDRAFT_CASE(TstIoTask, whenDoneMayDestroyTheTask)
UPDRAFT_CASE(TstIoTask, fetchResumesFromTheSchedulerWithTheBody)
UPDRAFT_CASE(TstIoTask, fetchCapsTheBody)
UPDRAFT_CASE(TstIoTask, destroyingAFetchingTaskAbortsTheCall)
UPDRAFT_CASE(TstIoTask, aResumePostedBeforeTheTaskWasDestroyedIsDropped)
