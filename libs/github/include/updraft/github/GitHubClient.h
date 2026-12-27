#pragma once
#include "updraft/base/Json.h"
#include "updraft/base/Result.h"
#include "updraft/github/Export.h"
#include "updraft/github/Release.h"
#include "updraft/io/Http.h"

#include <cstdint>
#include <functional>
#include <map>
#include <string>

namespace updraft
{

struct UPDRAFT_GITHUB_EXPORT GitHubConfig
{
    std::string apiBase = "https://api.github.com"; // or GHE: https://ghe.example/api/v3
    std::string token;                              // optional; required for private repos
    std::string userAgent = "Updraft/0.1";
    int timeoutMs = 30000;
    std::int64_t maxJsonBytes = 8 * 1024 * 1024;
};

// The request every GitHub call starts from: API headers, and the token only when `url` is on the API's own origin.
class UPDRAFT_GITHUB_EXPORT GitHubApi
{
public:
    static io::HttpRequest request(const GitHubConfig& config, const std::string& url, const std::string& accept);
    static std::string url(const GitHubConfig& config, const std::string& path); // apiBase + path
    static bool onApiOrigin(const GitHubConfig& config, const std::string& url);
    static std::string repoPath(const RepoRef& repo);                      // "/repos/<owner>/<repo>", encoded
    static std::string encode(std::string_view s, bool keepSlash = false); // all but unreserved characters as %XX
};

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

    const GitHubConfig& config() const { return m_config; }

    RateLimit rateLimit() const { return m_rateLimit; }

    void releaseByTag(const RepoRef& repo, const std::string& tag, std::function<void(base::Result<Release>)> cb);
    // Small assets (manifest.json, .sig) fetched into memory, capped at maxBytes.
    void fetchAsset(const ReleaseAsset& asset, std::function<void(base::Result<std::string>)> cb,
                    std::int64_t maxBytes = 4 * 1024 * 1024);
    // Raw file from a repository (e.g. channels.json in the policy repo). Pass the last ETag to get a cheap 304 (which
    // does not count against the rate limit).
    void fetchFile(const RepoRef& repo, const std::string& path, const std::string& ref, const std::string& knownEtag,
                   std::function<void(base::Result<FetchedFile>)> cb, std::int64_t maxBytes = 4 * 1024 * 1024);
    // For streaming a large asset with DownloadManager; no token unless `assetApiUrl` is on the API's origin.
    io::HttpRequest assetDownloadRequest(const std::string& assetApiUrl) const;

    static std::optional<Release> parseRelease(const base::Json& o);

private:
    struct Answer;
    void apiGet(const std::string& url, const std::string& accept, const std::string& etag, std::int64_t maxBytes,
                std::function<void(base::Result<Answer>)> cb);
    std::optional<base::Error> rateLimited() const;
    void noteRateLimit(const Answer& a);
    static std::optional<base::Error> failure(const Answer& a, const RateLimit& limit);

    GitHubConfig m_config;
    io::HttpClient& m_http;
    RateLimit m_rateLimit;

    // ETag cache for release JSON: 304s don't count against the rate limit.
    struct Cached
    {
        std::string etag, body;
    };

    std::map<std::string, Cached> m_etagCache;
};

} // namespace updraft
