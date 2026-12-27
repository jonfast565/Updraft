// +--------------------------------------------------------------------------------------------------+
// | File:        QtNetwork.h                                                                         |
// | Description: The Qt network stack for code that runs under a Qt event loop: a                    |
// |              QNetworkAccessManager (with an optional proxy), the io::HttpClient on it and an     |
// |              io::Scheduler on this thread's loop.                                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/io/Proxy.h"
#include "updraft/io/QtHttpClient.h"
#include "updraft/io/QtScheduler.h"
#include "updraft/io_qt/Export.h"

#include <memory>
#include <string>

class QNetworkAccessManager;

namespace updraft::io
{

// The Qt network stack for code that runs under a Qt event loop: a QNetworkAccessManager (with an optional proxy),
// the io::HttpClient on it and an io::Scheduler on this thread's loop. Whatever is given http() or scheduler() must be
// destroyed before this. Whether the connection is metered is io::Metered's.
class UPDRAFT_IO_QT_EXPORT QtNetwork
{
public:
    using Proxy = io::Proxy;

    QtNetwork();
    ~QtNetwork();
    QtNetwork(const QtNetwork&) = delete;
    QtNetwork& operator=(const QtNetwork&) = delete;

    void setProxy(const Proxy& p);

    HttpClient& http() { return *m_http; }

    Scheduler& scheduler() { return m_scheduler; }

private:
    std::unique_ptr<QNetworkAccessManager> m_nam;
    std::unique_ptr<QtHttpClient> m_http;
    QtScheduler m_scheduler;
};

} // namespace updraft::io
