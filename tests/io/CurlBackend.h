// +--------------------------------------------------------------------------------------------------+
// | File:        CurlBackend.h                                                                       |
// | Description: Runs the HTTP client tests on the curl client and the project's own event loop.     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Backend.h"
#include "updraft/io/EventLoop.h"

namespace updraft::test::httpcases
{

class CurlBackend final : public Backend
{
public:
    HttpClient& client() override { return m_client; }

    io::CurlHttpClient* curl() override { return &m_client; }

    void setProxy(const io::Proxy& p) override { m_client.setProxy(p); }

    void runUntil(const std::function<bool()>& done, int ms) override;

    void later(int ms, std::function<void()> f) override { m_loop.after(std::chrono::milliseconds(ms), std::move(f)); }

private:
    io::EventLoop m_loop;
    io::CurlHttpClient m_client{ m_loop };
};

} // namespace updraft::test::httpcases
