#include "updraft/core/Redirect.h"

#include <QFileInfo>

namespace updraft::net {

namespace {
int effectivePort(const QUrl &u) { return u.port(u.scheme() == u"https" ? 443 : 80); }
}

bool sameOrigin(const QUrl &a, const QUrl &b)
{
    return a.scheme().compare(b.scheme(), Qt::CaseInsensitive) == 0
        && a.host().compare(b.host(), Qt::CaseInsensitive) == 0 && effectivePort(a) == effectivePort(b);
}

RedirectDecision checkRedirect(const QUrl &origin, const QUrl &from, const QByteArray &location)
{
    RedirectDecision d;
    if (location.isEmpty()) {
        d.reason = QStringLiteral("redirect without Location");
        return d;
    }
    d.target = from.resolved(QUrl::fromEncoded(location));
    const QString scheme = d.target.scheme().toLower();
    if (!d.target.isValid() || d.target.host().isEmpty() || (scheme != u"http" && scheme != u"https")) {
        d.reason = QStringLiteral("refusing redirect to %1").arg(d.target.toDisplayString());
        return d;
    }
    if (from.scheme().compare(u"https", Qt::CaseInsensitive) == 0 && scheme != u"https") {
        d.reason = QStringLiteral("refusing https -> http downgrade");
        return d;
    }
    d.allowed = true;
    d.stripAuth = !sameOrigin(origin, d.target);
    return d;
}

int effectiveStatus(const QUrl &url, int httpStatus, int networkError)
{
    if (!url.isLocalFile()) return httpStatus;
    constexpr int kContentNotFound = 203, kContentAccessDenied = 201;
    if (networkError == kContentNotFound) return 404;
    if (networkError == kContentAccessDenied) return 403;
    const QFileInfo fi(url.toLocalFile());
    if (networkError != 0) return fi.isDir() ? 404 : 0;   // a directory is not a document
    return fi.isFile() ? 200 : 404;
}

} // namespace updraft::net
