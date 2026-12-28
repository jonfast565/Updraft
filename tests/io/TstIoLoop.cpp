#include "support/Test.h"
#include "updraft/io/EventLoop.h"
#include "updraft/io/ScopedHttpClient.h"
#include "updraft/io/ScopedScheduler.h"

#include <atomic>
#include <string>
#include <thread>
#ifndef _WIN32
#include <unistd.h>
#endif

using updraft::io::EventLoop;
using namespace std::chrono_literals;

class TstIoLoop
{
public:
    // What a ScopedScheduler scheduled never runs once it is gone; the inner loop carries on.
    void scopedSchedulerDropsItsWork()
    {
        EventLoop loop;
        std::string order;

        {
            updraft::io::ScopedScheduler scoped(loop);

            const auto path = [&]
            {
                order += 'x';
            };

            scoped.post(path);

            const auto callback = [&]
            {
                order += 'y';
            };

            scoped.after(5ms, callback);

            const auto addLate = [&]
            {
                order += 'z';
            };

            const auto kept = scoped.after(1ms, addLate);

            scoped.cancel(kept);
        }

        const auto addFirst = [&]
        {
            order += 'a';
        };

        loop.post(addFirst);

        const auto addLastAndStop = [&]
        {
            order += 'b';
            loop.stop();
        };

        loop.after(20ms, addLastAndStop);
        loop.run();
        UPDRAFT_COMPARE(order, std::string("ab"));
    }

    void scopedSchedulerRunsWhileAlive()
    {
        EventLoop loop;
        updraft::io::ScopedScheduler scoped(loop);
        std::string order;

        const auto work = [&]
        {
            const auto path = [&]
            {
                order += 'p';
            };

            scoped.post(path);
        };

        std::thread(work).join(); // post from another thread

        const auto callback = [&]
        {
            order += 't';
            loop.stop();
        };

        scoped.after(5ms, callback);
        loop.run();
        UPDRAFT_COMPARE(order, std::string("pt"));
    }

    // Calls still in flight when the ScopedHttpClient goes are aborted; finished ones are left alone.
    void scopedHttpClientAbortsInFlight()
    {
        struct Call : updraft::io::HttpCall
        {
            bool aborted = false;

            void abort() override { aborted = true; }

            std::size_t available() const override { return 0; }

            std::string read(std::size_t) override { return {}; }

            bool timedOut() const override { return false; }
        };

        struct Fake : updraft::io::HttpClient
        {
            std::vector<std::shared_ptr<Call>> calls;

            std::shared_ptr<updraft::io::HttpCall> send(updraft::io::HttpRequest, Handlers) override
            {
                calls.push_back(std::make_shared<Call>());
                return calls.back();
            }
        } fake;

        std::shared_ptr<updraft::io::HttpCall> held;

        {
            updraft::io::ScopedHttpClient scoped(fake);

            held = scoped.send({}, {});
            scoped.send({}, {});
            fake.calls[1].reset(); // finished and released by the backend
        }

        REQUIRE(fake.calls[0]->aborted);
        REQUIRE(held);
    }

    void timersRunInOrderAndCancel()
    {
        EventLoop loop;
        std::string order;

        const auto callback = [&]
        {
            order += 'c';
            loop.stop();
        };

        loop.after(30ms, callback);

        const auto addFirst = [&]
        {
            order += 'a';
        };

        loop.after(10ms, addFirst);

        const auto addDropped = [&]
        {
            order += 'x';
        };

        const auto dropped = loop.after(15ms, addDropped);

        const auto addSecond = [&]
        {
            order += 'b';
        };

        loop.after(20ms, addSecond);
        loop.cancel(dropped);

        const auto start = std::chrono::steady_clock::now();

        loop.run();
        UPDRAFT_COMPARE(order, std::string("abc"));
        REQUIRE(std::chrono::steady_clock::now() - start >= 30ms);
    }

    void postFromAnotherThreadRunsOnTheLoop()
    {
        EventLoop loop;
        std::atomic<int> sum{ 0 };
        std::thread::id ranOn;

        const auto work = [&]
        {
            for (int i = 1; i <= 100; ++i)
            {
                auto path = [&, i]
                {
                    sum += i;
                };

                loop.post(std::move(path));
            }

            const auto keepThread = [&]
            {
                ranOn = std::this_thread::get_id();
                loop.stop();
            };

            loop.post(keepThread);
        };

        std::thread thread(work);

        const auto callback = [&]
        {
            loop.stop();
        };

        loop.after(10s,
                   callback); // a safety net, never reached
        loop.run();
        thread.join();
        UPDRAFT_COMPARE(sum.load(), 5050);
        UPDRAFT_COMPARE(ranOn, std::this_thread::get_id());
    }

    void stopFromAnotherThread()
    {
        EventLoop loop;

        const auto work = [&]
        {
            std::this_thread::sleep_for(20ms);
            loop.stop();
        };

        std::thread thread(work);

        loop.run(); // returns, or the test times out
        thread.join();
    }

    // A server torn down right after start() stops its loop before the thread has entered run().
    void stopBeforeRunStillStops()
    {
        EventLoop loop;
        std::string ran;

        const auto path = [&]
        {
            ran += 'p';
        };

        loop.post(path);
        loop.stop();
        loop.run();
        UPDRAFT_COMPARE(ran, std::string("p")); // what was posted first still runs

        const auto callback = [&]
        {
            ran += 'a';
            loop.stop();
        };

        loop.after(5ms, callback);
        loop.run(); // the stop was consumed: this run lasts until the timer stops it
        UPDRAFT_COMPARE(ran, std::string("pa"));
    }

#ifndef _WIN32 // pipes: Windows watches sockets only (WSAPoll), which the test HTTP server covers
    void watchesAndUnwatchesInsideItsCallback()
    {
        EventLoop loop;
        int fds[2];

        UPDRAFT_COMPARE(::pipe(fds), 0);

        std::string got;
        EventLoop::Id w = 0;

        const auto callback = [&](int ready)
        {
            REQUIRE((ready & EventLoop::Read));

            char buf[16];
            const auto content = ::read(fds[0], buf, sizeof buf);

            if (content <= 0)
            {
                // the writer closed: the end of the stream is reported as readable
                loop.unwatch(w);
                loop.stop();
                return;
            }

            got.append(buf, std::size_t(content));
        };

        w = loop.watch(fds[0], EventLoop::Read, callback);

        const auto writePipe = [&]
        {
            [[maybe_unused]] auto n = ::write(fds[1], "hi", 2);
        };

        loop.after(5ms, writePipe);

        const auto closePipe = [&]
        {
            ::close(fds[1]);
        };

        loop.after(15ms, closePipe);

        const auto stopLoop = [&]
        {
            loop.stop();
        };

        loop.after(10s, stopLoop);
        loop.run();
        ::close(fds[0]);
        UPDRAFT_COMPARE(got, std::string("hi"));
    }

    void writableAndModify()
    {
        EventLoop loop;
        int fds[2];

        UPDRAFT_COMPARE(::pipe(fds), 0);

        int writable = 0;
        EventLoop::Id w = 0;

        const auto callback = [&](int ready)
        {
            REQUIRE((ready & EventLoop::Write));

            if (++writable == 3)
            {
                loop.modify(w, 0); // no more interest: no more calls
            }
        };

        w = loop.watch(fds[1], EventLoop::Write, callback);

        const auto stopLoop = [&]
        {
            loop.stop();
        };

        loop.after(50ms, stopLoop);
        loop.run();
        ::close(fds[0]);
        ::close(fds[1]);
        UPDRAFT_COMPARE(writable, 3);
    }
#endif
};

UPDRAFT_CASE(TstIoLoop, scopedSchedulerDropsItsWork)
UPDRAFT_CASE(TstIoLoop, scopedSchedulerRunsWhileAlive)
UPDRAFT_CASE(TstIoLoop, scopedHttpClientAbortsInFlight)
UPDRAFT_CASE(TstIoLoop, timersRunInOrderAndCancel)
UPDRAFT_CASE(TstIoLoop, postFromAnotherThreadRunsOnTheLoop)
UPDRAFT_CASE(TstIoLoop, stopFromAnotherThread)
UPDRAFT_CASE(TstIoLoop, stopBeforeRunStillStops)
#ifndef _WIN32
UPDRAFT_CASE(TstIoLoop, watchesAndUnwatchesInsideItsCallback)
UPDRAFT_CASE(TstIoLoop, writableAndModify)
#endif
