#include "updraft/github/ReleaseSource.h"
#include "updraft/core/Redirect.h"
#include "HttpGet.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>

namespace updraft {

// ---------------------------------------------------------------- GitHub

namespace {

class GitHubSource final : public ReleaseSource {
public:
    GitHubSource(GitHubClient &c, RepoRef policyRepo, QString policyRef) : m_c(c), m_repo(std::move(policyRepo)), m_ref(std::move(policyRef)) {}
    QString describe() const override { return QStringLiteral("GitHub %1").arg(m_repo.toString()); }
    void fetchPolicyFile(const QString &path, const QByteArray &etag, std::function<void(Result<FetchedFile>)> cb) override
    {
        m_c.fetchFile(m_repo, path, m_ref, etag, std::move(cb));
    }
    void releaseByTag(const QString &, const RepoRef &repo, const QString &tag, std::function<void(Result<Release>)> cb) override
    {
        m_c.releaseByTag(repo, tag, std::move(cb));
    }
    void fetchAsset(const ReleaseAsset &a, std::function<void(Result<QByteArray>)> cb, qint64 maxBytes) override { m_c.fetchAsset(a, std::move(cb), maxBytes); }
    QNetworkRequest downloadRequest(const QUrl &url) const override { return m_c.assetDownloadRequest(url); }

private:
    GitHubClient &m_c;
    RepoRef m_repo;
    QString m_ref;
};

// ---------------------------------------------------------------- static host (https / file)

class HttpSource final : public ReleaseSource {
public:
    HttpSource(QUrl base, QByteArray auth, QNetworkAccessManager *nam, QByteArray ua)
        : m_base(std::move(base)), m_auth(std::move(auth)), m_nam(nam), m_ua(std::move(ua))
    {
        if (!m_base.path().endsWith(u'/')) m_base.setPath(m_base.path() + u'/');   // resolved() keeps the last segment
    }
    QString describe() const override { return m_base.toDisplayString(QUrl::RemoveUserInfo); }

    QNetworkRequest downloadRequest(const QUrl &url) const override
    {
        QNetworkRequest r(url);
        r.setRawHeader("User-Agent", m_ua);
        r.setTransferTimeout(30000);
        if (!m_auth.isEmpty() && net::sameOrigin(url, m_base)) r.setRawHeader("Authorization", m_auth);
        return r;
    }

    void fetchPolicyFile(const QString &path, const QByteArray &etag, std::function<void(Result<FetchedFile>)> cb) override
    {
        if (path.isEmpty() || path.contains(QStringLiteral("..")) || path.startsWith(u'/') || path.contains(u'?') || path.contains(u'#')) {
            cb(Error{Error::Kind::Parse, QStringLiteral("policy path '%1' is not a relative path").arg(path)});
            return;
        }
        QNetworkRequest r = downloadRequest(QUrl::fromEncoded(QByteArray::fromStdString(StaticLayout::under(base(), path.toStdString()))));
        if (!etag.isEmpty()) r.setRawHeader("If-None-Match", etag);
        httpGet(m_nam, r, 4 * 1024 * 1024, [cb = std::move(cb), path](Result<HttpResult> res) {
            if (!res) { cb(res.error()); return; }
            if (res->status == 304) { FetchedFile f; f.notModified = true; f.etag = res->header("ETag"); cb(f); return; }
            if (res->status == 404) { cb(Error{Error::Kind::NotFound, QStringLiteral("%1 not found on the update server").arg(path), 404}); return; }
            if (res->status != 200) { cb(Error{Error::Kind::Http, QStringLiteral("%1: HTTP %2").arg(path).arg(res->status), res->status}); return; }
            FetchedFile f;
            f.bytes = res->body;
            f.etag = res->header("ETag");
            cb(f);
        });
    }

    void releaseByTag(const QString &product, const RepoRef &, const QString &tag, std::function<void(Result<Release>)> cb) override
    {
        if (!StaticLayout::validSegment(product.toStdString()) || !StaticLayout::validSegment(tag.toStdString())) {
            cb(Error{Error::Kind::Parse, QStringLiteral("'%1' / '%2' cannot be used in an update server path").arg(product, tag)});
            return;
        }
        const QUrl index = assetUrl(product, tag, QStringLiteral("index.json"));
        httpGet(m_nam, downloadRequest(index), 1024 * 1024, [this, cb = std::move(cb), product, tag](Result<HttpResult> res) {
            if (!res) { cb(res.error()); return; }
            if (res->status == 404) { cb(Error{Error::Kind::NotFound, QStringLiteral("release %1 of %2 not found on the update server").arg(tag, product), 404}); return; }
            if (res->status != 200) { cb(Error{Error::Kind::Http, QStringLiteral("release index: HTTP %1").arg(res->status), res->status}); return; }
            QJsonParseError pe;
            const QJsonObject o = QJsonDocument::fromJson(res->body, &pe).object();
            if (pe.error != QJsonParseError::NoError) { cb(Error{Error::Kind::Parse, QStringLiteral("release index is not JSON: %1").arg(pe.errorString())}); return; }
            if (o.value(u"tag").toString() != tag) { cb(Error{Error::Kind::Parse, QStringLiteral("release index is for '%1', not '%2'").arg(o.value(u"tag").toString(), tag)}); return; }
            Release rel;
            rel.tag = tag;
            rel.name = tag;
            rel.publishedAt = QDateTime::fromString(o.value(u"published").toString(), Qt::ISODate);
            qint64 id = 1;
            for (const QJsonValue &v : o.value(u"assets").toArray()) {
                const QJsonObject a = v.toObject();
                const QString name = a.value(u"name").toString();
                // the index is unsigned: it names files, it never supplies a URL
                if (!StaticLayout::validSegment(name.toStdString())) { cb(Error{Error::Kind::Parse, QStringLiteral("release index lists an invalid asset name '%1'").arg(name)}); return; }
                ReleaseAsset ra;
                ra.id = id++;
                ra.name = name;
                ra.size = qint64(a.value(u"size").toDouble(-1));
                ra.apiUrl = assetUrl(product, tag, name);
                ra.browserDownloadUrl = ra.apiUrl;
                rel.assets << ra;
            }
            cb(rel);
        });
    }

    void fetchAsset(const ReleaseAsset &asset, std::function<void(Result<QByteArray>)> cb, qint64 maxBytes) override
    {
        if (!net::sameOrigin(asset.apiUrl, m_base) || !asset.apiUrl.path().startsWith(m_base.path())) {
            cb(Error{Error::Kind::Http, QStringLiteral("asset URL is not on the update server")});
            return;
        }
        httpGet(m_nam, downloadRequest(asset.apiUrl), maxBytes, [cb = std::move(cb), name = asset.name](Result<HttpResult> res) {
            if (!res) { cb(res.error()); return; }
            if (res->status == 404) { cb(Error{Error::Kind::NotFound, QStringLiteral("%1 not found").arg(name), 404}); return; }
            if (res->status != 200) { cb(Error{Error::Kind::Http, QStringLiteral("%1: HTTP %2").arg(name).arg(res->status), res->status}); return; }
            cb(res->body);
        });
    }

private:
    std::string base() const { return m_base.toEncoded().toStdString(); }
    QUrl assetUrl(const QString &product, const QString &tag, const QString &name) const
    {
        return QUrl::fromEncoded(QByteArray::fromStdString(StaticLayout::assetUrl(base(), product.toStdString(), tag.toStdString(), name.toStdString())));
    }

    QUrl m_base;
    QByteArray m_auth;
    QNetworkAccessManager *m_nam;
    QByteArray m_ua;
};

} // namespace

std::unique_ptr<ReleaseSource> makeGitHubSource(GitHubClient &client, const RepoRef &policyRepo, const QString &policyRef)
{
    return std::make_unique<GitHubSource>(client, policyRepo, policyRef);
}

std::unique_ptr<ReleaseSource> makeHttpSource(QUrl base, QByteArray authorization, QNetworkAccessManager *nam, QByteArray userAgent)
{
    return std::make_unique<HttpSource>(std::move(base), std::move(authorization), nam, std::move(userAgent));
}


} // namespace updraft
