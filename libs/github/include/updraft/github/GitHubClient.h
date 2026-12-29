// +--------------------------------------------------------------------------------------------------+
// | File:        GitHubClient.h                                                                      |
// | Description: Asynchronous GitHub REST client on an io::HttpClient (not owned; it must outlive    |
// |              this client).                                                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-29                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Error.h"
#include "updraft/base/Json.h"
#include "updraft/base/Result.h"
#include "updraft/github/Export.h"
#include "updraft/github/FetchedFile.h"
#include "updraft/github/GitHubConfig.h"
#include "updraft/github/RateLimit.h"
#include "updraft/github/Release.h"
#include "updraft/github/ReleaseAsset.h"
#include "updraft/github/RepoRef.h"
#include "updraft/io/HttpClient.h"
#include "updraft/io/HttpRequest.h"

#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <vector>

namespace updraft
{

// Asynchronous GitHub REST client on an io::HttpClient (not owned; it must outlive this client). Callbacks run where
// the HTTP client runs them. Redirects are followed by hand so the Authorization header never reaches another host
// (asset downloads redirect to object storage).
class UPDRAFT_GITHUB_EXPORT GitHubClient
{
public:
    GitHubClient(GitHubConfig config, io::HttpClient& http)
        : m_config(std::move(config)),
          m_http(http)
    {}

    static constexpr int kPage = 30;

    const GitHubConfig& config() const { return m_config; }

    RateLimit rateLimit() const { return m_rateLimit; }

    void releaseByTag(const RepoRef& repo, const std::string& tag, std::function<void(base::Result<Release>)> cb);
    // The newest releases of a repository, at most kPage of them.
    void releases(const RepoRef& repo, std::function<void(base::Result<std::vector<Release>>)> cb);
    // `count` bytes of a large asset from `from` on, redirects followed: for whoever stores them itself.
    void fetchPart(const ReleaseAsset& asset, std::int64_t from, std::int64_t count,
                   std::function<void(base::Result<std::string>)> cb);
    // Small assets (manifest.json, .sig) fetched into memory, capped at maxBytes.
    void fetchAsset(const ReleaseAsset& asset, std::function<void(base::Result<std::string>)> cb,
                    std::int64_t maxBytes = 4 * 1024 * 1024);
    // Raw file from a repository (e.g. channels.json in the policy repo). Pass the last ETag to get a cheap 304 (which
    // does not count against the rate limit).
    void fetchFile(const RepoRef& repo, const std::string& path, const std::string& ref, const std::string& knownEtag,
                   std::function<void(base::Result<FetchedFile>)> cb, std::int64_t maxBytes = 4 * 1024 * 1024);
    // For streaming a large asset with DownloadManager; no token unless `assetApiUrl` is on the API's origin.
    io::HttpRequest assetDownloadRequest(const std::string& assetApiUrl) const;
    // Without a token by the public address, if there is one.
    io::HttpRequest assetDownloadRequest(const ReleaseAsset& asset) const;

    static std::optional<Release> parseRelease(const base::Json& o);

    // Goes on as for a public repository: files and downloads by their public addresses, which GitHub doesn't count.
    void dropToken() { m_config.token.clear(); }

private:
    struct Answer;
    // JSON of the API, from the cache when it did not change.
    void apiJson(const std::string& url, std::function<void(base::Result<base::Json>)> cb);
    void apiGet(const std::string& url, const std::string& accept, const std::string& etag, std::int64_t maxBytes,
                std::function<void(base::Result<Answer>)> cb);
    std::optional<base::Error> rateLimited() const;
    bool isPublic(const std::string& url) const; // an address that may be used without a token
    static std::optional<base::Error> failure(const Answer& a, const RateLimit& limit);

    GitHubConfig m_config;
    io::HttpClient& m_http;
    RateLimit m_rateLimit;

    // ETag cache for release JSON: 304s don't count against the rate limit.
    struct Cached
    {
        std::string etag;
        std::string body;
    };

    std::map<std::string, Cached> m_etagCache;
};

} // namespace updraft
