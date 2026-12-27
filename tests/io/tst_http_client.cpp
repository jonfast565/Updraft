// io::HttpClient on curl and io::EventLoop, served by libs/httpserver; the Qt backends run the same cases in
// tests/gui/io/tst_io_qt.
#include "HttpClientCases.h"
#include "updraft/io/EventLoop.h"

namespace updraft::test::httpcases
{

class CurlBackend final : public Backend
{
public:
    HttpClient& client() override { return m_client; }

    io::CurlHttpClient* curl() override { return &m_client; }

    void setProxy(const io::Proxy& p) override { m_client.setProxy(p); }

    void runUntil(const std::function<bool()>& done, int ms) override
    {
        const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(ms);
        std::function<void()> tick = [&]
        {
            if (done() || std::chrono::steady_clock::now() > end)
            {
                return m_loop.stop();
            }

            m_loop.after(5ms, tick);
        };

        m_loop.post(tick);
        m_loop.run();
    }

    void later(int ms, std::function<void()> f) override { m_loop.after(std::chrono::milliseconds(ms), std::move(f)); }

private:
    io::EventLoop m_loop;
    io::CurlHttpClient m_client{ m_loop };
};

std::vector<std::string> Backends::names()
{
    return { "curl" };
}

std::unique_ptr<Backend> Backends::make(const std::string&)
{
    return std::make_unique<CurlBackend>();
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
