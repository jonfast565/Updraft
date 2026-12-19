#pragma once
#include "updraft/core/Export.h"
#include <QString>
#include <QUrl>

// Qt adapters over base::Redirect and base::Url::sameOrigin, for the Qt callers (GitHubClient, DownloadManager).
namespace updraft::net {

UPDRAFT_CORE_EXPORT bool sameOrigin(const QUrl &a, const QUrl &b); // scheme + host (case-insensitive) + effective port

struct UPDRAFT_CORE_EXPORT RedirectDecision {
    bool allowed = false;
    bool stripAuth = false; // drop Authorization: target leaves the original origin
    QUrl target;
    QString reason;         // why it was refused
};

// `origin` is the URL of the first request in the chain; `from` the response that redirected;
// `location` the raw Location header. Only http/https targets are allowed, https never
// downgrades to http, and Authorization is stripped once the chain leaves `origin`.
UPDRAFT_CORE_EXPORT RedirectDecision checkRedirect(const QUrl &origin, const QUrl &from, const QByteArray &location);

// The HTTP status to act on. file: URLs (local and air-gapped mirrors) carry none: a readable file counts as 200, a
// missing one as 404, any other error as 0 (a network failure). `networkError` is QNetworkReply::NetworkError.
UPDRAFT_CORE_EXPORT int effectiveStatus(const QUrl &url, int httpStatus, int networkError);

} // namespace updraft::net
