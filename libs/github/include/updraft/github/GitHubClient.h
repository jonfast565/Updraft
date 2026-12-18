#pragma once
#include "updraft/github/Export.h"
#include "updraft/core/Result.h"
#include "updraft/github/Release.h"

#include <QHash>
#include <QJsonObject>
#include <QNetworkRequest>
#include <QObject>
#include <functional>

class QNetworkAccessManager;

namespace updraft {

struct HttpResult;

struct UPDRAFT_GITHUB_EXPORT GitHubConfig {
    QUrl apiBase = QUrl(QStringLiteral("https://api.github.com")); // or GHE: https://ghe.example/api/v3
    QString token;                                                   // optional; required for private repos
    QByteArray userAgent = "Updraft/0.1";
    int timeoutMs = 30000;
    qint64 maxJsonBytes = 8 * 1024 * 1024;
};

struct UPDRAFT_GITHUB_EXPORT FetchedFile {
    QByteArray bytes;
    QByteArray etag;
    bool notModified = false; // server answered 304 to the supplied ETag; bytes empty
};

// Asynchronous GitHub REST client. All callbacks run on the client's thread.
// Redirects are followed manually so the Authorization header is never sent to
// another host (GitHub asset downloads redirect to object storage).
class UPDRAFT_GITHUB_EXPORT GitHubClient : public QObject {
    Q_OBJECT
public:
    explicit GitHubClient(GitHubConfig config, QNetworkAccessManager *nam = nullptr, QObject *parent = nullptr);
    ~GitHubClient() override;

    const GitHubConfig &config() const { return m_config; }
    RateLimit rateLimit() const { return m_rateLimit; }
    QNetworkAccessManager *networkAccessManager() const { return m_nam; }

    // Newest first, as GitHub returns them. Drafts are only visible with a token that has push access.
    void listReleases(const RepoRef &repo, std::function<void(Result<QList<Release>>)> cb, int maxPages = 3);
    void releaseByTag(const RepoRef &repo, const QString &tag, std::function<void(Result<Release>)> cb);
    void latestRelease(const RepoRef &repo, std::function<void(Result<Release>)> cb);

    // Small assets (manifest.json, .sig) fetched into memory, capped at maxBytes.
    void fetchAsset(const ReleaseAsset &asset, std::function<void(Result<QByteArray>)> cb,
                    qint64 maxBytes = 4 * 1024 * 1024);

    // Raw file from a repository (e.g. channels.json in the policy repo). Pass the last
    // ETag to get a cheap 304 (which does not count against the rate limit).
    void fetchFile(const RepoRef &repo, const QString &path, const QString &ref, const QByteArray &knownEtag,
                   std::function<void(Result<FetchedFile>)> cb, qint64 maxBytes = 4 * 1024 * 1024);

    // Request for streaming a large asset with DownloadManager.
    QNetworkRequest assetDownloadRequest(const ReleaseAsset &asset) const;
    QNetworkRequest assetDownloadRequest(const QUrl &assetApiUrl) const;

    static std::optional<Release> parseRelease(const QJsonObject &o);

signals:
    void rateLimitChanged(const updraft::RateLimit &limit);

private:
    QNetworkRequest apiRequest(const QUrl &url, const QByteArray &accept) const;
    void apiGet(const QUrl &url, const QByteArray &accept, const QByteArray &etag, qint64 maxBytes,
                std::function<void(Result<HttpResult>)> cb);
    void fetchReleasePage(const RepoRef &repo, QUrl url, int pagesLeft, QList<Release> acc,
                          std::function<void(Result<QList<Release>>)> cb);
    void getRelease(const QUrl &url, std::function<void(Result<Release>)> cb);
    QUrl apiUrl(const QString &path) const;

    GitHubConfig m_config;
    QNetworkAccessManager *m_nam;
    RateLimit m_rateLimit;
    // In-memory ETag cache for JSON endpoints: 304s don't count against the rate limit.
    struct CachedResponse {
        QByteArray etag;
        QByteArray body;
        QByteArray link;
    };
    QHash<QUrl, CachedResponse> m_etagCache;
};

} // namespace updraft
