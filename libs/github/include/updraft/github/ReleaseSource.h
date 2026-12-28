// +--------------------------------------------------------------------------------------------------+
// | File:        ReleaseSource.h                                                                     |
// | Description: Where an agent finds its signed policy and the releases it names.                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Result.h"
#include "updraft/github/Export.h"
#include "updraft/github/FetchedFile.h"
#include "updraft/github/GitHubClient.h"
#include "updraft/github/Release.h"
#include "updraft/github/ReleaseAsset.h"
#include "updraft/github/RepoRef.h"
#include "updraft/github/StaticLayout.h"
#include "updraft/io/HttpClient.h"
#include "updraft/io/HttpRequest.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <string>

namespace updraft
{

// Where an agent finds its signed policy and the releases it names. Every document that matters is signed (policy,
// manifest) and every package is checked against the manifest's hash, so a source only has to deliver bytes: a
// tampered or wrong file fails verification, it is never trusted because of where it came from.
class UPDRAFT_GITHUB_EXPORT ReleaseSource
{
public:
    template <typename T>
    using Done = std::function<void(base::Result<T>)>;
    virtual ~ReleaseSource() = default;
    virtual std::string describe() const = 0; // for logs ("GitHub acme/policy", "https://updates.example.com/acme/")

    // The policy file (channels.json) or its signature, `path` relative to where the policy lives. Pass the last ETag
    // for a cheap 304.
    virtual void fetchPolicyFile(const std::string& path, const std::string& knownEtag, Done<FetchedFile> cb) = 0;
    // A product's release. `repo` is the product's GitHub repository (ignored by sources that are not GitHub).
    virtual void releaseByTag(const std::string& product, const RepoRef& repo, const std::string& tag,
                              Done<Release> cb) = 0;
    // A small asset (manifest.json and its .sig) into memory.
    virtual void fetchAsset(const ReleaseAsset& asset, Done<std::string> cb,
                            std::int64_t maxBytes = 4 * 1024 * 1024) = 0;
    // A request for DownloadManager (also used to rebuild requests for resumed downloads from a stored URL).
    // Credentials are only attached when the URL is the source's own origin.
    virtual io::HttpRequest downloadRequest(const std::string& url) const = 0;

    virtual io::HttpRequest downloadRequest(const ReleaseAsset& asset) const { return downloadRequest(asset.apiUrl); }

    // GitHub: the policy is a file in `policyRepo` at `policyRef`, releases are GitHub releases of each product's repo.
    static std::unique_ptr<ReleaseSource> gitHub(GitHubClient& client, const RepoRef& policyRepo,
                                                 const std::string& policyRef);
    // Any static host: an HTTPS folder, an S3 / R2 / GCS bucket served over HTTPS, or a file: folder (an air-gapped
    // mirror), laid out as StaticLayout says. `authorization` (optional) is sent as the Authorization header only to
    // `base`'s own origin: every redirect that leaves it drops the header. `http` must outlive the source.
    static std::unique_ptr<ReleaseSource> staticHost(std::string base, std::string authorization, io::HttpClient& http,
                                                     std::string userAgent = "Updraft/0.1");
};

} // namespace updraft
