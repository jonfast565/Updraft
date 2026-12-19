#pragma once
#include "updraft/github/Export.h"
#include "updraft/core/Result.h"
#include "updraft/github/GitHubClient.h"
#include "updraft/github/Release.h"
#include "updraft/github/StaticLayout.h"

#include <QMap>
#include <QNetworkRequest>
#include <QUrl>
#include <functional>
#include <memory>

class QNetworkAccessManager;

namespace updraft {

// Where an agent finds its signed policy and the releases it names. Every document that matters is signed (policy,
// manifest) and every package is checked against the manifest's hash, so a source only has to deliver bytes: a
// tampered or wrong file fails verification, it is never trusted because of where it came from.
class UPDRAFT_GITHUB_EXPORT ReleaseSource {
public:
    virtual ~ReleaseSource() = default;
    virtual QString describe() const = 0;   // for logs ("GitHub acme/policy", "https://updates.example.com/acme/")

    // The policy file (channels.json) or its signature, `path` relative to where the policy lives. Pass the last ETag
    // for a cheap 304.
    virtual void fetchPolicyFile(const QString &path, const QByteArray &knownEtag, std::function<void(Result<FetchedFile>)> cb) = 0;
    // A product's release. `repo` is the product's GitHub repository (ignored by sources that are not GitHub).
    virtual void releaseByTag(const QString &product, const RepoRef &repo, const QString &tag, std::function<void(Result<Release>)> cb) = 0;
    // A small asset (manifest.json and its .sig) into memory.
    virtual void fetchAsset(const ReleaseAsset &asset, std::function<void(Result<QByteArray>)> cb, qint64 maxBytes = 4 * 1024 * 1024) = 0;
    // A request for DownloadManager (also used to rebuild requests for resumed downloads from a stored URL). Credentials
    // are only attached when the URL is the source's own origin.
    virtual QNetworkRequest downloadRequest(const QUrl &url) const = 0;
    QNetworkRequest downloadRequest(const ReleaseAsset &asset) const { return downloadRequest(asset.apiUrl); }
};

// GitHub: the policy is a file in `policyRepo` at `policyRef`, releases are GitHub releases of each product's repo.
UPDRAFT_GITHUB_EXPORT std::unique_ptr<ReleaseSource> makeGitHubSource(GitHubClient &client, const RepoRef &policyRepo, const QString &policyRef);

// Any static host: an HTTPS folder, an S3 / R2 / GCS bucket served over HTTPS, or a file: folder (an air-gapped
// mirror). The layout is StaticLayout. `authorization` (optional) is sent as the Authorization header,
// only to `base`'s own origin: every redirect that leaves it drops the header.
UPDRAFT_GITHUB_EXPORT std::unique_ptr<ReleaseSource> makeHttpSource(QUrl base, QByteArray authorization, QNetworkAccessManager *nam,
                                                                    QByteArray userAgent = "Updraft/0.1");

// The static layout (URLs, index.json, writing a release folder) is StaticLayout.

} // namespace updraft
