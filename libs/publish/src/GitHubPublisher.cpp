#include "updraft/publish/GitHubPublisher.h"

#include <QEventLoop>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QUrlQuery>

namespace updraft::publish {

GitHubPublisher::GitHubPublisher(GitHubConfig config, QObject *parent) : QObject(parent), m_config(std::move(config))
{
    m_nam.setRedirectPolicy(QNetworkRequest::ManualRedirectPolicy);   // never forward the token to a redirect target
}

QUrl GitHubPublisher::api(const QString &path) const
{
    QUrl u = m_config.apiBase;
    QString base = u.path();
    if (base.endsWith('/')) base.chop(1);
    u.setPath(base + path);
    return u;
}

void GitHubPublisher::send(const QByteArray &verb, const QUrl &url, const QByteArray &contentType, const QByteArray &body, std::function<void(Reply)> cb)
{
    QNetworkRequest req(url);
    req.setRawHeader("Accept", "application/vnd.github+json");
    req.setRawHeader("User-Agent", m_config.userAgent);
    req.setRawHeader("X-GitHub-Api-Version", "2022-11-28");
    // The token goes to the API host and to GitHub's upload host for the same API; nowhere else.
    const bool sameOrigin = url.host() == m_config.apiBase.host() && url.port() == m_config.apiBase.port();
    const bool uploads = url.host() == u"uploads.github.com";
    if (!m_config.token.isEmpty() && (sameOrigin || uploads)) req.setRawHeader("Authorization", "Bearer " + m_config.token.toUtf8());
    if (!contentType.isEmpty()) req.setHeader(QNetworkRequest::ContentTypeHeader, contentType);
    req.setTransferTimeout(std::max(m_config.timeoutMs, 600000));   // uploads can be large
    QNetworkReply *r = m_nam.sendCustomRequest(req, verb, body);
    connect(r, &QNetworkReply::finished, this, [r, cb = std::move(cb)] {
        Reply out;
        out.status = r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        out.body = r->readAll();
        if (out.status == 0) out.netError = r->errorString();
        r->deleteLater();
        cb(out);
    });
}

Error GitHubPublisher::httpError(const Reply &r, const QString &what)
{
    if (r.status == 0) return Error{Error::Kind::Network, QStringLiteral("%1: %2").arg(what, r.netError)};
    const QString msg = QJsonDocument::fromJson(r.body).object().value("message").toString();
    const Error::Kind k = r.status == 404 ? Error::Kind::NotFound : Error::Kind::Http;
    QString hint;
    if (r.status == 401) hint = QStringLiteral(" (bad or missing token)");
    else if (r.status == 403) hint = QStringLiteral(" (token lacks write access?)");
    else if (r.status == 422) hint = QStringLiteral(" (already exists?)");
    return Error{k, QStringLiteral("%1: HTTP %2 %3%4").arg(what).arg(r.status).arg(msg, hint), r.status};
}

void GitHubPublisher::createRelease(const RepoRef &repo, const QString &tag, const QString &title, const QString &notes, bool prerelease,
                                    std::function<void(Result<CreatedRelease>)> cb)
{
    const QJsonObject body{{"tag_name", tag}, {"name", title.isEmpty() ? tag : title}, {"body", notes}, {"draft", false}, {"prerelease", prerelease}};
    send("POST", api(QStringLiteral("/repos/%1/%2/releases").arg(repo.owner, repo.repo)), "application/json",
         QJsonDocument(body).toJson(QJsonDocument::Compact), [this, cb = std::move(cb), tag](Reply r) {
             if (r.status != 201) { cb(httpError(r, QStringLiteral("creating release %1").arg(tag))); return; }
             const QJsonObject o = QJsonDocument::fromJson(r.body).object();
             CreatedRelease c;
             c.id = qint64(o.value("id").toDouble());
             c.tag = o.value("tag_name").toString(tag);
             QString up = o.value("upload_url").toString();
             up = up.left(up.indexOf('{'));   // strip the "{?name,label}" URI template
             c.uploadUrl = QUrl(up);
             if (c.id == 0 || !c.uploadUrl.isValid()) { cb(Error{Error::Kind::Parse, QStringLiteral("unexpected release response")}); return; }
             cb(c);
         });
}

void GitHubPublisher::uploadAsset(const CreatedRelease &release, const QString &name, const QByteArray &data, std::function<void(Result<qint64>)> cb)
{
    QUrl u = release.uploadUrl;
    QUrlQuery q;
    q.addQueryItem("name", name);
    u.setQuery(q);
    send("POST", u, "application/octet-stream", data, [cb = std::move(cb), name](Reply r) {
        if (r.status != 201) { cb(httpError(r, QStringLiteral("uploading %1").arg(name))); return; }
        cb(qint64(QJsonDocument::fromJson(r.body).object().value("id").toDouble()));
    });
}

void GitHubPublisher::putFile(const RepoRef &repo, const QString &path, const QString &branch, const QByteArray &data, const QString &message,
                              std::function<void(Result<QString>)> cb)
{
    QUrl u = api(QStringLiteral("/repos/%1/%2/contents/%3").arg(repo.owner, repo.repo, path));
    QUrlQuery q;
    if (!branch.isEmpty()) q.addQueryItem("ref", branch);
    u.setQuery(q);
    QUrl put = u;
    send("GET", u, {}, {}, [this, put, data, message, branch, cb = std::move(cb), path](Reply cur) mutable {
        QString sha;
        if (cur.status == 200) sha = QJsonDocument::fromJson(cur.body).object().value("sha").toString();
        else if (cur.status != 404) { cb(httpError(cur, QStringLiteral("reading %1").arg(path))); return; }
        QJsonObject body{{"message", message}, {"content", QString::fromLatin1(data.toBase64())}};
        if (!branch.isEmpty()) body["branch"] = branch;
        if (!sha.isEmpty()) body["sha"] = sha;   // update, guarded by the blob we just read
        QUrl pu = put;
        pu.setQuery(QUrlQuery());
        send("PUT", pu, "application/json", QJsonDocument(body).toJson(QJsonDocument::Compact), [cb = std::move(cb), path](Reply r) {
            if (r.status != 200 && r.status != 201) { cb(httpError(r, QStringLiteral("writing %1").arg(path))); return; }
            cb(QJsonDocument::fromJson(r.body).object().value("content").toObject().value("sha").toString());
        });
    });
}

template <typename T, typename Start>
static Result<T> waitFor(Start start)
{
    QEventLoop loop;
    std::optional<Result<T>> out;
    start([&](Result<T> r) { out.emplace(std::move(r)); loop.quit(); });
    if (!out) loop.exec();
    return std::move(*out);
}

Result<GitHubPublisher::CreatedRelease> GitHubPublisher::createReleaseSync(const RepoRef &repo, const QString &tag, const QString &title, const QString &notes, bool pre)
{
    return waitFor<CreatedRelease>([&](auto cb) { createRelease(repo, tag, title, notes, pre, cb); });
}
Result<qint64> GitHubPublisher::uploadAssetSync(const CreatedRelease &rel, const QString &name, const QByteArray &data)
{
    return waitFor<qint64>([&](auto cb) { uploadAsset(rel, name, data, cb); });
}
Result<QString> GitHubPublisher::putFileSync(const RepoRef &repo, const QString &path, const QString &branch, const QByteArray &data, const QString &msg)
{
    return waitFor<QString>([&](auto cb) { putFile(repo, path, branch, data, msg, cb); });
}

} // namespace updraft::publish
