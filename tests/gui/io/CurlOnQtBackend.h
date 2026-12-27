// +--------------------------------------------------------------------------------------------------+
// | File:        CurlOnQtBackend.h                                                                   |
// | Description: curl, but on a Qt event loop: what a Qt application (and the agent tests) use when  |
// |              they ask for the curl client.                                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "../../io/Backend.h"
#include "updraft/io/QtReactor.h"

#include <QTimer>

#include <cmath>
#include <cstring>

namespace updraft::test::httpcases
{

// curl, but on a Qt event loop: what a Qt application (and the agent tests) use when they ask for the curl client.
class CurlOnQtBackend final : public Backend
{
public:
    HttpClient& client() override { return m_client; }

    io::CurlHttpClient* curl() override { return &m_client; }

    void setProxy(const io::Proxy& p) override { m_client.setProxy(p); }

    void runUntil(const std::function<bool()>& done, int ms) override;

    void later(int ms, std::function<void()> f) override { QTimer::singleShot(ms, std::move(f)); }

private:
    io::QtReactor m_reactor;
    io::CurlHttpClient m_client{ m_reactor };
};

} // namespace updraft::test::httpcases

using namespace updraft::io;
