#include "updraft/core/Redirect.h"

#include "updraft/base/Redirect.h"
#include "updraft/base/Url.h"

#include <QFileInfo>

namespace updraft::net {

bool sameOrigin(const QUrl &a, const QUrl &b)
{
    const auto x = base::Url::parse(a.toEncoded().toStdString()), y = base::Url::parse(b.toEncoded().toStdString());
    return x && y && base::Url::sameOrigin(*x, *y);
}

RedirectDecision checkRedirect(const QUrl &origin, const QUrl &from, const QByteArray &location)
{
    const auto d = base::Redirect::check(origin.toEncoded().toStdString(), from.toEncoded().toStdString(), location.toStdString());
    RedirectDecision r;
    r.allowed = d.allowed;
    r.stripAuth = d.stripAuth;
    r.target = QUrl::fromEncoded(QByteArray::fromStdString(d.target));
    r.reason = QString::fromStdString(d.reason);
    return r;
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
