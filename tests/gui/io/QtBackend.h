// +--------------------------------------------------------------------------------------------------+
// | File:        QtBackend.h                                                                         |
// | Description: Runs the HTTP client tests on the Qt network adapter and event loop.                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "../../io/Backend.h"
#include "updraft/io/QtNetwork.h"

#include <QTimer>

#include <cmath>
#include <cstring>

namespace updraft::test::httpcases
{

class QtBackend final : public Backend
{
public:
    HttpClient& client() override { return m_net.http(); }

    void setProxy(const io::Proxy& p) override { m_net.setProxy(p); }

    void runUntil(const std::function<bool()>& done, int ms) override;

    void later(int ms, std::function<void()> f) override { QTimer::singleShot(ms, std::move(f)); }

private:
    io::QtNetwork m_net;
};

} // namespace updraft::test::httpcases

using namespace updraft::io;
