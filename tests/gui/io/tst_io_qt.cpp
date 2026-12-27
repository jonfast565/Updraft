// The io adapters on the Qt loop. io::HttpClient: Qt's QNetworkAccessManager (io::QtNetwork) and curl on io::QtReactor,
// which is what a Qt application gets when it asks for curl; the cases are tests/io/HttpClientCases.h. io::QtScheduler:
// timers, posts and tasks.
#include "../../io/HttpClientCases.h"
#include "updraft/io/QtNetwork.h"
#include "updraft/io/QtReactor.h"
#include "updraft/io/QtScheduler.h"
#include "updraft/io/Await.h"
#include "updraft/io/Task.h"
#include "updraft/io/Timer.h"

#include <QCoreApplication>
#include <QEventLoop>
#include <QTimer>

namespace updraft::test::httpcases
{

class QtBackend final : public Backend
{
public:
    HttpClient& client() override { return m_net.http(); }

    void setProxy(const io::Proxy& p) override { m_net.setProxy(p); }

    void runUntil(const std::function<bool()>& done, int ms) override
    {
        ::updraft::test::ElapsedTimer t;
        t.start();

        while (!done() && t.elapsed() < ms)
        {
            QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
        }
    }

    void later(int ms, std::function<void()> f) override { QTimer::singleShot(ms, std::move(f)); }

private:
    io::QtNetwork m_net;
};

// curl, but on a Qt event loop: what a Qt application (and the agent tests) use when they ask for the curl client.
class CurlOnQtBackend final : public Backend
{
public:
    HttpClient& client() override { return m_client; }

    io::CurlHttpClient* curl() override { return &m_client; }

    void setProxy(const io::Proxy& p) override { m_client.setProxy(p); }

    void runUntil(const std::function<bool()>& done, int ms) override
    {
        ::updraft::test::ElapsedTimer t;
        t.start();

        while (!done() && t.elapsed() < ms)
        {
            QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
        }
    }

    void later(int ms, std::function<void()> f) override { QTimer::singleShot(ms, std::move(f)); }

private:
    io::QtReactor m_reactor;
    io::CurlHttpClient m_client{ m_reactor };
};

std::vector<std::string> Backends::names()
{
    return { "qt", "curl-on-qt" };
}

std::unique_ptr<Backend> Backends::make(const std::string& name)
{
    if (name == "qt")
    {
        return std::make_unique<QtBackend>();
    }

    return std::make_unique<CurlOnQtBackend>();
}

} // namespace updraft::test::httpcases

UPDRAFT_CASE(TstHttpClient, goesThroughAProxy)
UPDRAFT_CASE(TstHttpClient, checksTlsAgainstTheSystemStore)
UPDRAFT_CASE(TstHttpClient, followsTheProxyResolver)
UPDRAFT_CASE(TstHttpClient, getsAResponse)
UPDRAFT_CASE(TstHttpClient, sendsMethodBodyAndHeaders)
UPDRAFT_CASE(TstHttpClient, redirectsAndErrorStatusesAreResponses)
UPDRAFT_CASE(TstHttpClient, transportFailuresAreNetworkErrors)
UPDRAFT_CASE(TstHttpClient, timesOutWhenTheServerGoesQuiet)
UPDRAFT_CASE(TstHttpClient, cancelsAndAborts)
UPDRAFT_CASE(TstHttpClient, pullModeReadsAtTheCallersPace)
UPDRAFT_CASE(TstHttpClient, readsFileUrls)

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
    const int a = co_await sleepThen(s, 20ms, 1, trace);
    const int b = co_await sleepThen(s, 5ms, 2, trace);
    co_return a + b;
}

} // namespace

class TstQtScheduler
{
public:
    void qtSchedulerRunsTimersAndPostsAndCancels()
    {
        QtScheduler s;
        std::string order;
        s.after(20ms,
                [&]
                {
                    order += 'b';
                });
        const auto dropped = s.after(10ms,
                                     [&]
                                     {
                                         order += 'x';
                                     });
        s.post(
            [&]
            {
                order += 'a';
            });
        s.cancel(dropped);
        s.cancel(dropped); // twice is harmless
        UPDRAFT_TRY_COMPARE(order, std::string("ab"), 2000);
        std::string trace;
        Task<int> t = sum(s, &trace);
        bool ended = false;
        t.start(
            [&]
            {
                ended = true;
            });
        UPDRAFT_TRY(ended, 2000);
        UPDRAFT_COMPARE(t.result(), 3);
    }

    void qtSchedulerDropsTimersWhenDestroyed()
    {
        bool ran = false;

        {
            QtScheduler s;
            s.after(5ms,
                    [&]
                    {
                        ran = true;
                    });
            s.post(
                [&]
                {
                    ran = true;
                });
        }

        ::updraft::test::Wait::wait(30);
        REQUIRE(!ran);
    }
};

UPDRAFT_CASE(TstQtScheduler, qtSchedulerRunsTimersAndPostsAndCancels)
UPDRAFT_CASE(TstQtScheduler, qtSchedulerDropsTimersWhenDestroyed)
