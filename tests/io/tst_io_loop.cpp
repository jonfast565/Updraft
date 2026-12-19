#include "updraft/io/EventLoop.h"

#include <QtTest>

#include <atomic>
#include <string>
#include <thread>
#include <unistd.h>

using updraft::io::EventLoop;
using namespace std::chrono_literals;

class TstIoLoop : public QObject {
    Q_OBJECT
private slots:
    void timersRunInOrderAndCancel()
    {
        EventLoop loop;
        std::string order;
        loop.after(30ms, [&] { order += 'c'; loop.stop(); });
        loop.after(10ms, [&] { order += 'a'; });
        const auto dropped = loop.after(15ms, [&] { order += 'x'; });
        loop.after(20ms, [&] { order += 'b'; });
        loop.cancel(dropped);
        const auto start = std::chrono::steady_clock::now();
        loop.run();
        QCOMPARE(order, std::string("abc"));
        QVERIFY(std::chrono::steady_clock::now() - start >= 30ms);
    }

    void postFromAnotherThreadRunsOnTheLoop()
    {
        EventLoop loop;
        std::atomic<int> sum{0};
        std::thread::id ranOn;
        std::thread t([&] {
            for (int i = 1; i <= 100; ++i) loop.post([&, i] { sum += i; });
            loop.post([&] { ranOn = std::this_thread::get_id(); loop.stop(); });
        });
        loop.after(10s, [&] { loop.stop(); });   // a safety net, never reached
        loop.run();
        t.join();
        QCOMPARE(sum.load(), 5050);
        QCOMPARE(ranOn, std::this_thread::get_id());
    }

    void stopFromAnotherThread()
    {
        EventLoop loop;
        std::thread t([&] { std::this_thread::sleep_for(20ms); loop.stop(); });
        loop.run();   // returns, or the test times out
        t.join();
    }

    // A server torn down right after start() stops its loop before the thread has entered run().
    void stopBeforeRunStillStops()
    {
        EventLoop loop;
        std::string ran;
        loop.post([&] { ran += 'p'; });
        loop.stop();
        loop.run();
        QCOMPARE(ran, std::string("p"));   // what was posted first still runs
        loop.after(5ms, [&] { ran += 'a'; loop.stop(); });
        loop.run();   // the stop was consumed: this run lasts until the timer stops it
        QCOMPARE(ran, std::string("pa"));
    }

    void watchesAndUnwatchesInsideItsCallback()
    {
        EventLoop loop;
        int fds[2];
        QCOMPARE(::pipe(fds), 0);
        std::string got;
        EventLoop::Id w = 0;
        w = loop.watch(fds[0], EventLoop::Read, [&](int ready) {
            QVERIFY(ready & EventLoop::Read);
            char buf[16];
            const auto n = ::read(fds[0], buf, sizeof buf);
            if (n <= 0) {   // the writer closed: the end of the stream is reported as readable
                loop.unwatch(w);
                loop.stop();
                return;
            }
            got.append(buf, std::size_t(n));
        });
        loop.after(5ms, [&] { [[maybe_unused]] auto n = ::write(fds[1], "hi", 2); });
        loop.after(15ms, [&] { ::close(fds[1]); });
        loop.after(10s, [&] { loop.stop(); });
        loop.run();
        ::close(fds[0]);
        QCOMPARE(got, std::string("hi"));
    }

    void writableAndModify()
    {
        EventLoop loop;
        int fds[2];
        QCOMPARE(::pipe(fds), 0);
        int writable = 0;
        EventLoop::Id w = 0;
        w = loop.watch(fds[1], EventLoop::Write, [&](int ready) {
            QVERIFY(ready & EventLoop::Write);
            if (++writable == 3) loop.modify(w, 0);   // no more interest: no more calls
        });
        loop.after(50ms, [&] { loop.stop(); });
        loop.run();
        ::close(fds[0]);
        ::close(fds[1]);
        QCOMPARE(writable, 3);
    }
};

QTEST_GUILESS_MAIN(TstIoLoop)
#include "tst_io_loop.moc"
