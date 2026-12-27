#include "updraft/io/EventLoop.h"
#include "updraft/io/Scoped.h"

#include "Test.h"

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
            scoped.post(
                [&]
                {
                    order += 'x';
                });
            scoped.after(5ms,
                         [&]
                         {
                             order += 'y';
                         });
            const auto kept = scoped.after(1ms,
                                           [&]
                                           {
                                               order += 'z';
                                           });
            scoped.cancel(kept);
        }

        loop.post(
            [&]
            {
                order += 'a';
            });
        loop.after(20ms,
                   [&]
                   {
                       order += 'b';
                       loop.stop();
                   });
        loop.run();
        UPDRAFT_COMPARE(order, std::string("ab"));
    }

    void scopedSchedulerRunsWhileAlive()
    {
        EventLoop loop;
        updraft::io::ScopedScheduler scoped(loop);
        std::string order;
        std::thread(
            [&]
            {
                scoped.post(
                    [&]
                    {
                        order += 'p';
                    });
            })
            .join(); // post from another thread
        scoped.after(5ms,
                     [&]
                     {
                         order += 't';
                         loop.stop();
                     });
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
        loop.after(30ms,
                   [&]
                   {
                       order += 'c';
                       loop.stop();
                   });
        loop.after(10ms,
                   [&]
                   {
                       order += 'a';
                   });
        const auto dropped = loop.after(15ms,
                                        [&]
                                        {
                                            order += 'x';
                                        });
        loop.after(20ms,
                   [&]
                   {
                       order += 'b';
                   });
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
        std::thread t(
            [&]
            {
                for (int i = 1; i <= 100; ++i)
                {
                    loop.post(
                        [&, i]
                        {
                            sum += i;
                        });
                }

                loop.post(
                    [&]
                    {
                        ranOn = std::this_thread::get_id();
                        loop.stop();
                    });
            });
        loop.after(10s,
                   [&]
                   {
                       loop.stop();
                   }); // a safety net, never reached
        loop.run();
        t.join();
        UPDRAFT_COMPARE(sum.load(), 5050);
        UPDRAFT_COMPARE(ranOn, std::this_thread::get_id());
    }

    void stopFromAnotherThread()
    {
        EventLoop loop;
        std::thread t(
            [&]
            {
                std::this_thread::sleep_for(20ms);
                loop.stop();
            });
        loop.run(); // returns, or the test times out
        t.join();
    }

    // A server torn down right after start() stops its loop before the thread has entered run().
    void stopBeforeRunStillStops()
    {
        EventLoop loop;
        std::string ran;
        loop.post(
            [&]
            {
                ran += 'p';
            });
        loop.stop();
        loop.run();
        UPDRAFT_COMPARE(ran, std::string("p")); // what was posted first still runs
        loop.after(5ms,
                   [&]
                   {
                       ran += 'a';
                       loop.stop();
                   });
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
        w = loop.watch(fds[0], EventLoop::Read,
                       [&](int ready)
                       {
                           REQUIRE((ready & EventLoop::Read));
                           char buf[16];
                           const auto n = ::read(fds[0], buf, sizeof buf);

                           if (n <= 0)
                           { // the writer closed: the end of the stream is reported as readable
                               loop.unwatch(w);
                               loop.stop();
                               return;
                           }

                           got.append(buf, std::size_t(n));
                       });
        loop.after(5ms,
                   [&]
                   {
                       [[maybe_unused]] auto n = ::write(fds[1], "hi", 2);
                   });
        loop.after(15ms,
                   [&]
                   {
                       ::close(fds[1]);
                   });
        loop.after(10s,
                   [&]
                   {
                       loop.stop();
                   });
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
        w = loop.watch(fds[1], EventLoop::Write,
                       [&](int ready)
                       {
                           REQUIRE((ready & EventLoop::Write));

                           if (++writable == 3)
                           {
                               loop.modify(w, 0); // no more interest: no more calls
                           }
                       });
        loop.after(50ms,
                   [&]
                   {
                       loop.stop();
                   });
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
