#pragma once
#include "updraft/core/Result.h"
#include "updraft/github/GitHubClient.h"
#include "updraft/publish/Export.h"
#include "updraft/io/Http.h"

#include <QNetworkAccessManager>
#include <functional>
#include <memory>

namespace updraft::publish {

// The write half of the GitHub API that publishing needs. Blocking convenience wrappers (`*Sync`) exist for the CLI.
// The token is only ever sent to `apiBase` (never to the upload URL's host unless it is the same origin or the
// official uploads host); it is never logged.
class UPDRAFT_PUBLISH_EXPORT GitHubPublisher : public QObject {
    Q_OBJECT
public:
    explicit GitHubPublisher(GitHubConfig config, QObject *parent = nullptr);
    ~GitHubPublisher() override;

    struct CreatedRelease { qint64 id = 0; QString tag; QUrl uploadUrl; };

    void createRelease(const RepoRef &repo, const QString &tag, const QString &title, const QString &notes, bool prerelease,
                       std::function<void(Result<CreatedRelease>)> cb);
    void uploadAsset(const CreatedRelease &release, const QString &name, const QByteArray &data, std::function<void(Result<qint64>)> cb);
    // Creates or updates a file via the contents API (reads the current blob sha first so updates don't clobber a concurrent edit).
    void putFile(const RepoRef &repo, const QString &path, const QString &branch, const QByteArray &data, const QString &message,
                 std::function<void(Result<QString>)> cb);

    Result<CreatedRelease> createReleaseSync(const RepoRef &repo, const QString &tag, const QString &title, const QString &notes, bool prerelease);
    Result<qint64> uploadAssetSync(const CreatedRelease &release, const QString &name, const QByteArray &data);
    Result<QString> putFileSync(const RepoRef &repo, const QString &path, const QString &branch, const QByteArray &data, const QString &message);

private:
    struct Reply { int status = 0; QByteArray body; QString netError; };
    void send(const QByteArray &verb, const QUrl &url, const QByteArray &contentType, const QByteArray &body, std::function<void(Reply)> cb);
    QUrl api(const QString &path) const;
    static Error httpError(const Reply &r, const QString &what);

    GitHubConfig m_config;
    QNetworkAccessManager m_nam;
    std::unique_ptr<io::HttpClient> m_http;   // on m_nam
};

} // namespace updraft::publish
