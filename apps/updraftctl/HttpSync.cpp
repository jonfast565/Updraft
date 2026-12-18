#include "HttpSync.h"

#include "updraft/core/Redirect.h"
#include "updraft/io/QtHttpClient.h"

#include <QEventLoop>
#include <QNetworkAccessManager>
#include <QUrl>

using namespace updraft;

HttpSync::Reply HttpSync::run(io::HttpRequest request, const Options &options)
{
    QNetworkAccessManager nam;
    io::QtHttpClient client(&nam);
    const QUrl origin = QUrl::fromEncoded(QByteArray::fromStdString(request.url));
    for (int hop = 0;; ++hop) {
        Reply reply;
        io::HttpResponse head;
        bool stopped = false;
        QEventLoop loop;
        io::HttpClient::Handlers h;
        h.onResponse = [&](const io::HttpResponse &r) {
            head = r;
            reply.status = r.status;
            if (options.onHead && !(r.status >= 300 && r.status < 400)) options.onHead(r);
            return true;
        };
        h.onData = [&](std::string_view chunk) {
            if (head.status >= 300 && head.status < 400) return true;   // a redirect's body is not the answer
            if (!options.onChunk) { reply.body.append(chunk.data(), qsizetype(chunk.size())); return true; }
            stopped = !options.onChunk(chunk);
            return !stopped;
        };
        h.onDone = [&](const base::Error *e) {
            if (e && !stopped) reply.error = QString::fromStdString(e->message);
            loop.quit();
        };
        client.send(request, std::move(h));
        loop.exec();
        if (stopped) reply.error = QStringLiteral("stopped");

        const bool redirect = reply.status >= 300 && reply.status < 400 && !head.header("Location").empty();
        if (!options.followRedirects || !redirect || !reply.error.isEmpty()) return reply;
        if (hop >= kMaxHops) return Reply{reply.status, {}, QStringLiteral("too many redirects")};
        const auto d = net::checkRedirect(origin, QUrl::fromEncoded(QByteArray::fromStdString(head.url)),
                                          QByteArray::fromStdString(head.header("Location")));
        if (!d.allowed) return Reply{reply.status, {}, d.reason};
        request.url = d.target.toEncoded().toStdString();
        if (d.stripAuth) request.setHeader("Authorization", "");
    }
}
