#include "updraft/github/GitHubClient.h"
#include "HttpGet.h"
#include "updraft/core/Redirect.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QRegularExpression>
#include <QTimeZone>
#include <QUrlQuery>

namespace updraft {

RepoRef RepoRef::parse(const QString &s)
{
    const QStringList p = s.split(u'/');
    if (p.size() != 2)
        return {};
    return {p[0].trimmed(), p[1].trimmed()};
}

const ReleaseAsset *Release::asset(const QString &n) const
{
    for (const auto &a : assets)
        if (a.name == n)
            return &a;
    return nullptr;
}

namespace {
QByteArray kJson = "application/vnd.github+json";

// Parses the RFC 8288 Link header and returns rel="next", if any.
QUrl nextLink(const QByteArray &link)
{
    static const QRegularExpression re(QStringLiteral(R"(<([^>]+)>\s*;\s*rel="next")"));
    const auto m = re.match(QString::fromLatin1(link));
    return m.hasMatch() ? QUrl(m.captured(1)) : QUrl();
}
} // namespace

GitHubClient::GitHubClient(GitHubConfig config, QNetworkAccessManager *nam, QObject *parent)
    : QObject(parent), m_config(std::move(config)), m_nam(nam ? nam : new QNetworkAccessManager(this))
{
}

GitHubClient::~GitHubClient() = default;

QUrl GitHubClient::apiUrl(const QString &path) const
{
    QUrl u = m_config.apiBase;
    QString base = u.path();
    if (base.endsWith(u'/'))
        base.chop(1);
    u.setPath(base + path);
    return u;
}

QNetworkRequest GitHubClient::apiRequest(const QUrl &url, const QByteArray &accept) const
{
    QNetworkRequest req(url);
    req.setRawHeader("Accept", accept);
    req.setRawHeader("User-Agent", m_config.userAgent);
    req.setRawHeader("X-GitHub-Api-Version", "2022-11-28");
    if (!m_config.token.isEmpty())
        req.setRawHeader("Authorization", "Bearer " + m_config.token.toUtf8());
    req.setTransferTimeout(m_config.timeoutMs);
    return req;
}

void GitHubClient::apiGet(const QUrl &url, const QByteArray &accept, const QByteArray &etag, qint64 maxBytes,
                          std::function<void(Result<HttpResult>)> cb)
{
    if (m_rateLimit.remaining == 0 && m_rateLimit.reset.isValid()
        && QDateTime::currentDateTimeUtc() < m_rateLimit.reset) {
        Error e{Error::Kind::RateLimited, QStringLiteral("GitHub API rate limit exhausted until %1")
                                              .arg(m_rateLimit.reset.toString(Qt::ISODate))};
        e.retryAfter = m_rateLimit.reset;
        cb(e);
        return;
    }

    QNetworkRequest req = apiRequest(url, accept);
    if (!etag.isEmpty())
        req.setRawHeader("If-None-Match", etag);

    httpGet(m_nam, req, maxBytes, [this, cb = std::move(cb)](Result<HttpResult> r) {
        if (!r) {
            cb(r.error());
            return;
        }
        const HttpResult &h = *r;
        if (const QByteArray rem = h.header("X-RateLimit-Remaining"); !rem.isEmpty()) {
            m_rateLimit.remaining = rem.toInt();
            m_rateLimit.limit = h.header("X-RateLimit-Limit").toInt();
            m_rateLimit.reset = QDateTime::fromSecsSinceEpoch(h.header("X-RateLimit-Reset").toLongLong(), QTimeZone::UTC);
            emit rateLimitChanged(m_rateLimit);
        }
        if (h.status == 403 || h.status == 429) {
            QDateTime retry;
            if (const QByteArray ra = h.header("Retry-After"); !ra.isEmpty())
                retry = QDateTime::currentDateTimeUtc().addSecs(ra.toLongLong());
            else if (m_rateLimit.remaining == 0)
                retry = m_rateLimit.reset;
            if (retry.isValid() || h.status == 429) {
                Error e{Error::Kind::RateLimited, QStringLiteral("GitHub API rate limited"), h.status};
                e.retryAfter = retry;
                cb(e);
                return;
            }
        }
        if (h.status == 404) {
            cb(Error{Error::Kind::NotFound, QStringLiteral("not found"), 404});
            return;
        }
        if (h.status != 200 && h.status != 304) {
            QString msg = QJsonDocument::fromJson(h.body).object().value(u"message").toString();
            cb(Error{Error::Kind::Http, QStringLiteral("HTTP %1 %2").arg(h.status).arg(msg).trimmed(), h.status});
            return;
        }
        cb(r);
    });
}

std::optional<Release> GitHubClient::parseRelease(const QJsonObject &o)
{
    if (!o.contains(u"id") || !o.contains(u"tag_name"))
        return std::nullopt;
    Release r;
    r.id = o.value(u"id").toInteger();
    r.tag = o.value(u"tag_name").toString();
    r.name = o.value(u"name").toString();
    r.draft = o.value(u"draft").toBool();
    r.prerelease = o.value(u"prerelease").toBool();
    r.publishedAt = QDateTime::fromString(o.value(u"published_at").toString(), Qt::ISODate);
    for (const QJsonValue &av : o.value(u"assets").toArray()) {
        const QJsonObject a = av.toObject();
        ReleaseAsset asset;
        asset.id = a.value(u"id").toInteger();
        asset.name = a.value(u"name").toString();
        asset.size = a.value(u"size").toInteger();
        asset.contentType = a.value(u"content_type").toString();
        asset.apiUrl = QUrl(a.value(u"url").toString());
        asset.browserDownloadUrl = QUrl(a.value(u"browser_download_url").toString());
        if (asset.name.isEmpty() || !asset.apiUrl.isValid())
            return std::nullopt;
        r.assets.append(asset);
    }
    return r;
}

void GitHubClient::fetchReleasePage(const RepoRef &repo, QUrl url, int pagesLeft, QList<Release> acc,
                                    std::function<void(Result<QList<Release>>)> cb)
{
    const QByteArray cachedEtag = m_etagCache.value(url).etag;
    apiGet(url, kJson, cachedEtag, m_config.maxJsonBytes,
           [this, repo, url, pagesLeft, acc = std::move(acc), cb = std::move(cb)](Result<HttpResult> r) mutable {
               if (!r) {
                   cb(r.error());
                   return;
               }
               QByteArray body = r->body;
               QByteArray link = r->header("Link");
               if (r->status == 304) {
                   // A 304 need not repeat Link; use the one cached with the body.
                   const CachedResponse c = m_etagCache.value(url);
                   body = c.body;
                   link = c.link;
               } else if (const QByteArray et = r->header("ETag"); !et.isEmpty()) {
                   m_etagCache.insert(url, {et, body, link});
               }
               const QJsonDocument doc = QJsonDocument::fromJson(body);
               if (!doc.isArray()) {
                   cb(Error{Error::Kind::Parse, QStringLiteral("releases: expected JSON array")});
                   return;
               }
               for (const QJsonValue &v : doc.array()) {
                   auto rel = parseRelease(v.toObject());
                   if (!rel) {
                       cb(Error{Error::Kind::Parse, QStringLiteral("releases: malformed release entry")});
                       return;
                   }
                   acc.append(*rel);
               }
               const QUrl next = nextLink(link);
               if (next.isValid() && pagesLeft > 1 && net::sameOrigin(next, m_config.apiBase))
                   fetchReleasePage(repo, next, pagesLeft - 1, std::move(acc), std::move(cb));
               else
                   cb(std::move(acc));
           });
}

void GitHubClient::listReleases(const RepoRef &repo, std::function<void(Result<QList<Release>>)> cb, int maxPages)
{
    QUrl url = apiUrl(QStringLiteral("/repos/%1/%2/releases").arg(repo.owner, repo.repo));
    QUrlQuery q;
    q.addQueryItem(QStringLiteral("per_page"), QStringLiteral("100"));
    url.setQuery(q);
    fetchReleasePage(repo, url, std::max(1, maxPages), {}, std::move(cb));
}

void GitHubClient::getRelease(const QUrl &url, std::function<void(Result<Release>)> cb)
{
    apiGet(url, kJson, m_etagCache.value(url).etag, m_config.maxJsonBytes, [this, url, cb = std::move(cb)](Result<HttpResult> r) {
        if (!r) {
            cb(r.error());
            return;
        }
        QByteArray body = r->body;
        if (r->status == 304)
            body = m_etagCache.value(url).body;
        else if (const QByteArray et = r->header("ETag"); !et.isEmpty())
            m_etagCache.insert(url, {et, body, {}});
        auto rel = parseRelease(QJsonDocument::fromJson(body).object());
        if (!rel) {
            cb(Error{Error::Kind::Parse, QStringLiteral("release: malformed JSON")});
            return;
        }
        cb(*rel);
    });
}

void GitHubClient::releaseByTag(const RepoRef &repo, const QString &tag, std::function<void(Result<Release>)> cb)
{
    getRelease(apiUrl(QStringLiteral("/repos/%1/%2/releases/tags/%3")
                          .arg(repo.owner, repo.repo, QString::fromLatin1(QUrl::toPercentEncoding(tag)))),
               std::move(cb));
}

void GitHubClient::latestRelease(const RepoRef &repo, std::function<void(Result<Release>)> cb)
{
    getRelease(apiUrl(QStringLiteral("/repos/%1/%2/releases/latest").arg(repo.owner, repo.repo)), std::move(cb));
}

QNetworkRequest GitHubClient::assetDownloadRequest(const QUrl &assetApiUrl) const
{
    QNetworkRequest req = apiRequest(assetApiUrl, "application/octet-stream");
    // Never hand the token to a host other than the configured API (URLs may come from the DB).
    if (!net::sameOrigin(assetApiUrl, m_config.apiBase))
        req.setRawHeader("Authorization", QByteArray());
    return req;
}

QNetworkRequest GitHubClient::assetDownloadRequest(const ReleaseAsset &asset) const
{
    return assetDownloadRequest(asset.apiUrl);
}

void GitHubClient::fetchAsset(const ReleaseAsset &asset, std::function<void(Result<QByteArray>)> cb, qint64 maxBytes)
{
    if (!net::sameOrigin(asset.apiUrl, m_config.apiBase)) {
        cb(Error{Error::Kind::Http, QStringLiteral("asset URL is not on the configured API host")});
        return;
    }
    httpGet(m_nam, assetDownloadRequest(asset), maxBytes, [cb = std::move(cb)](Result<HttpResult> r) {
        if (!r) {
            cb(r.error());
            return;
        }
        if (r->status == 404) {
            cb(Error{Error::Kind::NotFound, QStringLiteral("asset not found"), 404});
            return;
        }
        if (r->status != 200) {
            cb(Error{Error::Kind::Http, QStringLiteral("asset download: HTTP %1").arg(r->status), r->status});
            return;
        }
        cb(r->body);
    });
}

void GitHubClient::fetchFile(const RepoRef &repo, const QString &path, const QString &ref, const QByteArray &knownEtag,
                             std::function<void(Result<FetchedFile>)> cb, qint64 maxBytes)
{
    QString encodedPath;
    for (const QString &seg : path.split(u'/', Qt::SkipEmptyParts))
        encodedPath += u'/' + QString::fromLatin1(QUrl::toPercentEncoding(seg));
    QUrl url = apiUrl(QStringLiteral("/repos/%1/%2/contents").arg(repo.owner, repo.repo) + encodedPath);
    if (!ref.isEmpty()) {
        QUrlQuery q;
        q.addQueryItem(QStringLiteral("ref"), ref);
        url.setQuery(q);
    }
    apiGet(url, "application/vnd.github.raw", knownEtag, maxBytes, [cb = std::move(cb)](Result<HttpResult> r) {
        if (!r) {
            cb(r.error());
            return;
        }
        FetchedFile f;
        f.etag = r->header("ETag");
        f.notModified = r->status == 304;
        if (!f.notModified)
            f.bytes = r->body;
        cb(std::move(f));
    });
}

} // namespace updraft
