// +--------------------------------------------------------------------------------------------------+
// | File:        Exchange.h                                                                          |
// | Description: One exchange: forwards the head once, then data (pushed or announced), then the     |
// |              outcome.                                                                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Error.h"
#include "updraft/io/HttpCall.h"
#include "updraft/io/HttpClient.h"

#include <QFileInfo>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPointer>
#include <QUrl>

namespace updraft::io
{

// One exchange: forwards the head once, then data (pushed or announced), then the outcome.
class Exchange : public HttpCall
{
    // A local file answers with Qt's content codes, not an HTTP status: they become the status a server would give.
    static int effectiveStatus(const QUrl& url, int httpStatus, int networkError);

    static HttpResponse responseOf(QNetworkReply* reply);

    // Qt's codes 1-199 are transport and proxy failures; 200 and up mirror an HTTP status or a protocol answer.
    static bool transportFailure(QNetworkReply::NetworkError e)
    {
        return e > QNetworkReply::NoError && e < QNetworkReply::ContentAccessDenied;
    }

public:
    Exchange(QNetworkReply* reply, HttpClient::Handlers h)
        : m_reply(reply),
          m_h(std::move(h))
    {}

    // Safe from inside a handler: the reply (and the connections that keep this exchange alive) goes away later.
    void abort() override;

    bool timedOut() const override { return m_timedOut; }

    std::size_t available() const override { return m_reply ? std::size_t(m_reply->bytesAvailable()) : 0; }

    std::string read(std::size_t maxBytes) override;

    void onReadyRead();

    void onFinished();

private:
    // Hands the head over once; a file URL or a failed reply only knows its status at the end.
    bool headersOnce();

    void cancel()
    {
        m_cancelled = true;

        if (m_reply)
        {
            m_reply->abort();
        }
    }

    void done(std::optional<base::Error> e);

    QPointer<QNetworkReply> m_reply;
    HttpClient::Handlers m_h;
    bool m_headersSent = false;
    bool m_cancelled = false;
    bool m_done = false;
    bool m_timedOut = false;
};

} // namespace updraft::io
