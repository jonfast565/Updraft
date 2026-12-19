#pragma once
#include "updraft/io_qt/Export.h"
#include "updraft/io/QtHttpClient.h"
#include "updraft/io/QtScheduler.h"

#include <memory>
#include <string>

class QNetworkAccessManager;

namespace updraft::io {

// The Qt network stack for code that runs under a Qt event loop: a QNetworkAccessManager (with an optional proxy),
// the io::HttpClient on it, an io::Scheduler on this thread's loop, and whether the connection is metered. Whatever
// is given http() or scheduler() must be destroyed before this.
class UPDRAFT_IO_QT_EXPORT QtNetwork {
public:
    struct Proxy {
        bool socks5 = false;   // else an HTTP proxy
        std::string host;
        int port = 0;
        std::string user, password;
    };

    QtNetwork();
    ~QtNetwork();
    QtNetwork(const QtNetwork &) = delete;
    QtNetwork &operator=(const QtNetwork &) = delete;

    void setProxy(const Proxy &p);
    HttpClient &http() { return *m_http; }
    Scheduler &scheduler() { return m_scheduler; }
    static bool metered();   // from the platform's network information backend; false when there is none

private:
    std::unique_ptr<QNetworkAccessManager> m_nam;
    std::unique_ptr<QtHttpClient> m_http;
    QtScheduler m_scheduler;
};

} // namespace updraft::io
