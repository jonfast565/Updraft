#pragma once
#include "updraft/io_qt/Export.h"
#include "updraft/io/Http.h"

#include <vector>

class QNetworkAccessManager;
class QNetworkRequest;

namespace updraft::io
{

// io::HttpClient on a QNetworkAccessManager (not owned; it must outlive this client). Callbacks run on the manager's
// thread. Redirects are never followed (ManualRedirectPolicy). Destroying the client aborts what is still in flight,
// so no handler runs after its owner is gone.
class UPDRAFT_IO_QT_EXPORT QtHttpClient : public HttpClient
{
public:
    explicit QtHttpClient(QNetworkAccessManager* nam)
        : m_nam(nam)
    {}

    ~QtHttpClient() override;
    QtHttpClient(const QtHttpClient&) = delete;
    QtHttpClient& operator=(const QtHttpClient&) = delete;
    std::shared_ptr<HttpCall> send(HttpRequest request, Handlers handlers) override;

private:
    QNetworkAccessManager* m_nam;
    std::vector<std::weak_ptr<HttpCall>> m_calls;
};

} // namespace updraft::io
