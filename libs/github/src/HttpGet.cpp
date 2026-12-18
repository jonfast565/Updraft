#include "HttpGet.h"
#include "updraft/core/Redirect.h"
#include "updraft/io/QtHttpClient.h"

#include <QNetworkRequest>
#include <memory>

namespace updraft {

QByteArray HttpResult::header(const QByteArray &name) const
{
    for (const auto &h : headers)
        if (h.first.compare(name, Qt::CaseInsensitive) == 0)
            return h.second;
    return {};
}

namespace {

bool isRedirect(int status) { return status == 301 || status == 302 || status == 303 || status == 307 || status == 308; }

io::HttpRequest toIo(const QNetworkRequest &q)
{
    io::HttpRequest r;
    r.url = q.url().toEncoded().toStdString();
    for (const QByteArray &name : q.rawHeaderList()) r.headers.push_back({name.toStdString(), q.rawHeader(name).toStdString()});
    r.timeoutMs = q.transferTimeout();
    return r;
}

// One GET through the io seam; redirects are checked here (origin, scheme downgrade, credentials) and followed by hand.
class Get : public std::enable_shared_from_this<Get> {
public:
    Get(std::shared_ptr<io::HttpClient> client, QUrl origin, qint64 maxBytes, std::function<void(Result<HttpResult>)> cb)
        : m_client(std::move(client)), m_origin(std::move(origin)), m_maxBytes(maxBytes), m_cb(std::move(cb))
    {
    }

    void run(io::HttpRequest request, int hopsLeft)
    {
        m_request = std::move(request);
        m_hopsLeft = hopsLeft;
        m_result = {};
        m_tooLarge = false;
        auto self = shared_from_this();
        m_client->send(m_request, {[self](const io::HttpResponse &r) { return self->onResponse(r); },
                                   [self](std::string_view chunk) { return self->onData(chunk); },
                                   [self](const base::Error *e) { self->onDone(e); }});
    }

private:
    bool onResponse(const io::HttpResponse &r)
    {
        m_response = r;
        const std::string length = r.header("Content-Length");
        if (m_maxBytes > 0 && !length.empty() && std::strtoll(length.c_str(), nullptr, 10) > m_maxBytes) return tooLarge();
        return true;
    }

    bool onData(std::string_view chunk)
    {
        m_result.body.append(chunk.data(), qsizetype(chunk.size()));
        return m_maxBytes > 0 && m_result.body.size() > m_maxBytes ? tooLarge() : true;
    }

    bool tooLarge()
    {
        m_tooLarge = true;
        return false;
    }

    void onDone(const base::Error *e)
    {
        if (m_tooLarge) return m_cb(Error{Error::Kind::TooLarge, QStringLiteral("response exceeds %1 bytes").arg(m_maxBytes)});
        if (e) return m_cb(Error(*e));
        if (isRedirect(m_response.status)) return redirect();
        m_result.status = m_response.status;
        for (const auto &h : m_response.headers) m_result.headers.append({QByteArray::fromStdString(h.name), QByteArray::fromStdString(h.value)});
        m_cb(std::move(m_result));
    }

    void redirect()
    {
        const int status = m_response.status;
        if (m_hopsLeft <= 0) return m_cb(Error{Error::Kind::Http, QStringLiteral("too many redirects"), status});
        const QUrl from = QUrl::fromEncoded(QByteArray::fromStdString(m_response.url));
        const auto d = net::checkRedirect(m_origin, from, QByteArray::fromStdString(m_response.header("Location")));
        if (!d.allowed) return m_cb(Error{Error::Kind::Http, d.reason, status});
        io::HttpRequest next = m_request;
        next.url = d.target.toEncoded().toStdString();
        if (d.stripAuth) next.setHeader("Authorization", "");
        run(std::move(next), m_hopsLeft - 1);
    }

    std::shared_ptr<io::HttpClient> m_client;
    QUrl m_origin;
    qint64 m_maxBytes;
    std::function<void(Result<HttpResult>)> m_cb;
    io::HttpRequest m_request;
    io::HttpResponse m_response;
    HttpResult m_result;
    int m_hopsLeft = 0;
    bool m_tooLarge = false;
};

} // namespace

void httpGet(QNetworkAccessManager *nam, QNetworkRequest request, qint64 maxBytes,
             std::function<void(Result<HttpResult>)> cb)
{
    auto get = std::make_shared<Get>(std::make_shared<io::QtHttpClient>(nam), request.url(), maxBytes, std::move(cb));
    get->run(toIo(request), 5);
}

} // namespace updraft
