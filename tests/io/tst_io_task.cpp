#include "updraft/io/Await.h"
#include "updraft/io/EventLoop.h"
#include "updraft/io/Timer.h"

#include <algorithm>
#include "updraft/io/QtScheduler.h"
#include "updraft/io/Task.h"

#include "Test.h"
#include <QtCore>

#include <stdexcept>
#include <string>

using namespace updraft::io;
using namespace std::chrono_literals;

namespace {

// An HttpClient the test drives by hand: it keeps the handlers and says whether the call was aborted.
class FakeHttp : public HttpClient {
public:
    struct Call : HttpCall {
        Handlers h;
        bool aborted = false;
        void abort() override { aborted = true; }
        std::size_t available() const override { return 0; }
        std::string read(std::size_t) override { return {}; }
        bool timedOut() const override { return false; }
    };
    std::shared_ptr<HttpCall> send(HttpRequest request, Handlers handlers) override
    {
        last = std::make_shared<Call>();
        last->h = std::move(handlers);
        urls.push_back(request.url);
        return last;
    }
    // Completes the last call (status 200 and `body`) unless it was aborted.
    void complete(const std::string &body, int status = 200)
    {
        if (last->aborted) return;
        HttpResponse r;
        r.status = status;
        last->h.onResponse(r);
        if (!body.empty() && !last->h.onData(body)) { last->h.onDone(nullptr); return; }
        last->h.onDone(nullptr);
    }
    std::shared_ptr<Call> last;
    std::vector<std::string> urls;
};

Task<int> sleepThen(Scheduler &s, std::chrono::milliseconds d, int v, std::string *trace)
{
    co_await Sleep(s, d);
    *trace += std::to_string(v);
    co_return v;
}

Task<int> sum(Scheduler &s, std::string *trace)
{
    const int a = co_await sleepThen(s, 20ms, 1, trace);
    const int b = co_await sleepThen(s, 5ms, 2, trace);
    co_return a + b;
}

Task<void> throwsAfter(Scheduler &s)
{
    co_await Sleep(s, 1ms);
    throw std::runtime_error("boom");
}

Task<std::string> catches(Scheduler &s)
{
    try {
        co_await throwsAfter(s);
    } catch (const std::exception &e) {
        co_return std::string("caught ") + e.what();
    }
    co_return "none";
}

Task<std::string> get(FakeHttp &http, Scheduler &s, std::string url, bool *after, std::size_t cap = Fetch::kDefaultMaxBody)
{
    HttpRequest r;
    r.url = std::move(url);
    FetchResult res = co_await Fetch(http, s, r, cap);
    *after = true;
    co_return res.ok() ? std::to_string(res.response.status) + ":" + res.body : "error:" + res.error->message;
}

} // namespace

class TstIoTask : public QObject {
public:
    void tasksChainAndReturnValues()
    {
        EventLoop loop;
        std::string trace;
        Task<int> t = sum(loop, &trace);
        REQUIRE(!t.done());   // lazy: nothing runs before start()
        t.start([&] { loop.stop(); });
        loop.after(5s, [&] { loop.stop(); });
        loop.run();
        REQUIRE(t.done());
        UPDRAFT_COMPARE(t.result(), 3);
        UPDRAFT_COMPARE(trace, std::string("12"));
    }

    void exceptionsReachTheAwaiter()
    {
        EventLoop loop;
        Task<std::string> t = catches(loop);
        t.start([&] { loop.stop(); });
        loop.run();
        UPDRAFT_COMPARE(t.result(), std::string("caught boom"));
        Task<void> bare = throwsAfter(loop);
        bare.start([&] { loop.stop(); });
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
        once.setCallback([&] { trace += "o"; });
        once.start(50ms);
        once.start(5ms);                     // restarted: fires once, at the new time
        auto dropped = std::make_unique<Timer>(loop);
        dropped->setCallback([&] { trace += "x"; });
        dropped->start(5ms);
        dropped.reset();                     // destroyed while armed: never fires
        Timer stopped(loop);
        stopped.setCallback([&] { trace += "s"; });
        stopped.start(5ms);
        stopped.stop();
        REQUIRE(!stopped.isActive());
        Timer repeat(loop);
        int n = 0;
        repeat.setRepeating(true);
        repeat.setCallback([&] { trace += "r"; if (++n == 3) repeat.stop(); });
        repeat.start(2ms);
        loop.after(200ms, [&] { loop.stop(); });
        loop.run();
        std::sort(trace.begin(), trace.end());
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
        loop.after(2ms, [&] { t.reset(); });
        loop.after(60ms, [&] { loop.stop(); });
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
        t->start([&] { value = t->result(); t.reset(); loop.stop(); });
        loop.run();
        UPDRAFT_COMPARE(value, 7);
        REQUIRE(!t);
    }

    void fetchResumesFromTheSchedulerWithTheBody()
    {
        EventLoop loop;
        FakeHttp http;
        bool after = false;
        Task<std::string> t = get(http, loop, "https://example.com/a", &after);
        t.start([&] { loop.stop(); });
        UPDRAFT_COMPARE(http.urls.size(), std::size_t(1));
        http.complete("hello");
        REQUIRE(!after);   // not resumed inside the backend's callback
        loop.run();
        UPDRAFT_COMPARE(t.result(), std::string("200:hello"));
    }

    void fetchCapsTheBody()
    {
        EventLoop loop;
        FakeHttp http;
        bool after = false;
        Task<std::string> t = get(http, loop, "https://example.com/big", &after, 4);
        t.start([&] { loop.stop(); });
        http.complete("too long");
        loop.run();
        REQUIRE(QString::fromStdString(t.result()).startsWith("error:the response is larger than 4"));
    }

    void destroyingAFetchingTaskAbortsTheCall()
    {
        EventLoop loop;
        FakeHttp http;
        bool after = false;
        auto t = std::make_unique<Task<std::string>>(get(http, loop, "https://example.com/slow", &after));
        t->start();
        const auto call = http.last;
        t.reset();
        REQUIRE(call->aborted);
        REQUIRE(!after);
    }

    // The call ended and its resume was posted, then the task went away before the loop ran it.
    void aResumePostedBeforeTheTaskWasDestroyedIsDropped()
    {
        EventLoop loop;
        FakeHttp http;
        bool after = false;
        auto t = std::make_unique<Task<std::string>>(get(http, loop, "https://example.com/x", &after));
        t->start();
        http.complete("late");
        t.reset();
        loop.after(10ms, [&] { loop.stop(); });
        loop.run();
        REQUIRE(!after);
        REQUIRE(!http.last->aborted);   // it had finished: nothing to abort
    }

    void qtSchedulerRunsTimersAndPostsAndCancels()
    {
        QtScheduler s;
        std::string order;
        s.after(20ms, [&] { order += 'b'; });
        const auto dropped = s.after(10ms, [&] { order += 'x'; });
        s.post([&] { order += 'a'; });
        s.cancel(dropped);
        s.cancel(dropped);   // twice is harmless
        UPDRAFT_TRY_COMPARE(order, std::string("ab"), 2000);
        std::string trace;
        Task<int> t = sum(s, &trace);
        bool ended = false;
        t.start([&] { ended = true; });
        UPDRAFT_TRY(ended, 2000);
        UPDRAFT_COMPARE(t.result(), 3);
    }

    void qtSchedulerDropsTimersWhenDestroyed()
    {
        bool ran = false;
        {
            QtScheduler s;
            s.after(5ms, [&] { ran = true; });
            s.post([&] { ran = true; });
        }
        ::updraft::test::Wait::wait(30);
        REQUIRE(!ran);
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
UPDRAFT_CASE(TstIoTask, qtSchedulerRunsTimersAndPostsAndCancels)
UPDRAFT_CASE(TstIoTask, qtSchedulerDropsTimersWhenDestroyed)
