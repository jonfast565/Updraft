#pragma once
#include "updraft/io_qt/Export.h"
#include "updraft/io/Http.h"

class QNetworkAccessManager;
class QNetworkRequest;

namespace updraft::io {

// io::HttpClient on a QNetworkAccessManager (not owned; it must outlive this client and its requests). Callbacks run
// on the manager's thread. Redirects are never followed (ManualRedirectPolicy).
class UPDRAFT_IO_QT_EXPORT QtHttpClient : public HttpClient {
public:
    explicit QtHttpClient(QNetworkAccessManager *nam) : m_nam(nam) {}
    std::shared_ptr<HttpCall> send(HttpRequest request, Handlers handlers) override;

    // URL, raw headers and transfer timeout of a QNetworkRequest (what Updraft's callers set), as an io request.
    static HttpRequest fromQt(const QNetworkRequest &request);

private:
    QNetworkAccessManager *m_nam;
};

} // namespace updraft::io
