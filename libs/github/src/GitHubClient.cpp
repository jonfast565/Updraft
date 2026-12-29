#include "updraft/github/GitHubClient.h"

#include "HttpGet.h"
#include "HttpResult.h"
#include "updraft/base/Json.h"
#include "updraft/base/Text.h"
#include "updraft/base/Url.h"
#include "updraft/github/GitHubApi.h"

#include <cstdlib>

namespace updraft
{

using base::Json;
using Kind = base::Error::Kind;

struct GitHubClient::Answer
{
    int status = 0;
    std::string body;
    std::string etag;
};

std::optional<base::Error> GitHubClient::rateLimited() const
{
    if (m_rateLimit.remaining != 0 || !m_rateLimit.reset || base::Time::now() >= *m_rateLimit.reset)
    {
        return std::nullopt;
    }

    base::Error error
    {
        Kind::RateLimited,
        "GitHub API rate limit exhausted until " + base::Time::toIso(*m_rateLimit.reset)
    };

    error.retryAfter = m_rateLimit.reset;
    return error;
}

// The error a status stands for, or nullopt for 200 and 304.
std::optional<base::Error> GitHubClient::failure(const Answer& a, const RateLimit& limit)
{
    if (a.status == 403 || a.status == 429)
    {
        const std::optional<base::TimePoint> retry = limit.remaining == 0 ? limit.reset : std::nullopt;
        if (retry || a.status == 429)
        {
            base::Error error
            {
                Kind::RateLimited,
                "GitHub API rate limited",
                a.status
            };

            error.retryAfter = retry;
            return error;
        }
    }

    if (a.status == 404)
    {
        return base::Error
        {
            Kind::NotFound,
            "not found",
            404
        };
    }

    if (a.status == 200 || a.status == 304)
    {
        return std::nullopt;
    }

    const auto doc = Json::parse(a.body);
    const std::string msg = doc ? (*doc)["message"].asString() : std::string();
    return base::Error
    {
        Kind::Http,
        base::Text::trimmed("HTTP " + std::to_string(a.status) + " " + msg +
                            (a.status == 401 ? " (bad or missing token)" : "")),
        a.status
    };
}

void GitHubClient::apiGet(const std::string& url, const std::string& accept, const std::string& etag,
                          std::int64_t maxBytes, std::function<void(base::Result<Answer>)> cb)
{
    // the public addresses of files have no part in that limit
    if (const auto limited = GitHubApi::onApiOrigin(m_config, url) ? rateLimited() : std::nullopt)
    {
        return cb(*limited);
    }

    io::HttpRequest req = GitHubApi::request(m_config, url, accept);

    if (!etag.empty())
    {
        req.setHeader("If-None-Match", etag);
    }

    auto prompt = [this, cb = std::move(cb)](base::Result<HttpResult> r)
    {
        if (!r)
        {
            return cb(r.error());
        }

        if (const std::string rem = r->header("X-RateLimit-Remaining"); !rem.empty())
        {
            m_rateLimit.remaining = std::atoi(rem.c_str());
            m_rateLimit.limit = std::atoi(r->header("X-RateLimit-Limit").c_str());
            m_rateLimit.reset =
                base::TimePoint(std::chrono::seconds(std::atoll(r->header("X-RateLimit-Reset").c_str())));
        }

        Answer answer
        {
            r->status,
            std::move(r->body),
            r->header("ETag")
        };

        if (answer.status == 403 || answer.status == 429)
        {
            if (const std::string ra = r->header("Retry-After"); !ra.empty())
            {
                base::Error error
                {
                    Kind::RateLimited,
                    "GitHub API rate limited",
                    answer.status
                };

                error.retryAfter = base::Time::now() + std::chrono::seconds(std::atoll(ra.c_str()));
                return cb(error);
            }
        }

        if (const auto currentFailure = failure(answer, m_rateLimit))
        {
            return cb(*currentFailure);
        }

        cb(std::move(answer));
    };

    HttpGet::run(m_http, std::move(req), maxBytes, std::move(prompt));
}

std::optional<Release> GitHubClient::parseRelease(const Json& o)
{
    if (!o.isObject() || !o.contains("id") || !o.contains("tag_name"))
    {
        return std::nullopt;
    }

    Release release;
    release.id = o["id"].asInt();
    release.tag = o["tag_name"].asString();
    release.name = o["name"].asString();
    release.draft = o["draft"].asBool();
    release.prerelease = o["prerelease"].asBool();
    release.publishedAt = base::Time::parseIso(o["published_at"].asString());

    for (const Json& a : o["assets"].array())
    {
        ReleaseAsset asset;
        asset.id = a["id"].asInt();
        asset.name = a["name"].asString();
        asset.size = a["size"].asInt();
        asset.contentType = a["content_type"].asString();
        asset.apiUrl = a["url"].asString();
        asset.browserDownloadUrl = a["browser_download_url"].asString();

        if (asset.name.empty() || !base::Url::parse(asset.apiUrl))
        {
            return std::nullopt;
        }

        release.assets.push_back(std::move(asset));
    }

    return release;
}

void GitHubClient::apiJson(const std::string& url, std::function<void(base::Result<Json>)> cb)
{
    const auto cached = m_etagCache.find(url);

    auto takeAnswer = [this, url, cb = std::move(cb)](base::Result<Answer> r)
    {
        if (!r)
        {
            return cb(r.error());
        }

        std::string body = std::move(r->body);

        if (r->status == 304)
        {
            body = m_etagCache[url].body;
        }
        else if (!r->etag.empty())
        {
            m_etagCache[url] = { r->etag, body };
        }

        auto doc = Json::parse(body);

        if (!doc)
        {
            return cb(base::Error
            {
                Kind::Parse,
                "release: malformed JSON"
            });
        }

        cb(std::move(*doc));
    };

    apiGet(url, "application/vnd.github+json", cached == m_etagCache.end() ? std::string() : cached->second.etag,
           m_config.maxJsonBytes, std::move(takeAnswer));
}

void GitHubClient::releaseByTag(const RepoRef& repo, const std::string& tag,
                                std::function<void(base::Result<Release>)> cb)
{
    auto takeRelease = [cb = std::move(cb)](base::Result<Json> doc)
    {
        if (!doc)
        {
            return cb(doc.error());
        }

        auto release = parseRelease(*doc);

        if (!release)
        {
            return cb(base::Error
            {
                Kind::Parse,
                "release: malformed JSON"
            });
        }

        cb(std::move(*release));
    };

    apiJson(GitHubApi::url(m_config, GitHubApi::repoPath(repo) + "/releases/tags/" + GitHubApi::encode(tag)),
            std::move(takeRelease));
}

void GitHubClient::releases(const RepoRef& repo, std::function<void(base::Result<std::vector<Release>>)> cb)
{
    auto takeReleases = [cb = std::move(cb)](base::Result<Json> doc)
    {
        if (!doc)
        {
            return cb(doc.error());
        }

        std::vector<Release> all;

        for (const Json& one : doc->array())
        {
            if (auto release = parseRelease(one))
            {
                all.push_back(std::move(*release));
            }
        }

        if (!doc->isArray() || all.size() != doc->size())
        {
            return cb(base::Error
            {
                Kind::Parse,
                "releases: malformed JSON"
            });
        }

        cb(std::move(all));
    };

    apiJson(GitHubApi::url(m_config, GitHubApi::repoPath(repo) + "/releases?per_page=" + std::to_string(kPage)),
            std::move(takeReleases));
}

void GitHubClient::fetchPart(const ReleaseAsset& asset, std::int64_t from, std::int64_t count,
                             std::function<void(base::Result<std::string>)> cb)
{
    io::HttpRequest request = assetDownloadRequest(asset);

    request.setHeader("Range", "bytes=" + std::to_string(from) + "-" + std::to_string(from + count - 1));

    auto takePart = [cb = std::move(cb), from, name = asset.name](base::Result<HttpResult> r)
    {
        if (!r)
        {
            return cb(r.error());
        }

        if (r->status == 206 || (r->status == 200 && from == 0)) // 200: all of it, and no more than was asked for
        {
            return cb(std::move(r->body));
        }

        cb(base::Error
        {
            r->status == 404 ? Kind::NotFound : Kind::Http,
            name + ": HTTP " + std::to_string(r->status),
            r->status
        });
    };

    HttpGet::run(m_http, std::move(request), count, std::move(takePart));
}

io::HttpRequest GitHubClient::assetDownloadRequest(const std::string& assetApiUrl) const
{
    return GitHubApi::request(m_config, assetApiUrl, "application/octet-stream"); // the token only on the API's origin
}

bool GitHubClient::isPublic(const std::string& url) const
{
    const auto parsed = base::Url::parse(url);

    return m_config.token.empty() && parsed && (parsed->scheme() == "https" || !m_config.apiBase.starts_with("https:"));
}

io::HttpRequest GitHubClient::assetDownloadRequest(const ReleaseAsset& asset) const
{
    return assetDownloadRequest(isPublic(asset.browserDownloadUrl) ? asset.browserDownloadUrl : asset.apiUrl);
}

void GitHubClient::fetchAsset(const ReleaseAsset& asset, std::function<void(base::Result<std::string>)> cb,
                              std::int64_t maxBytes)
{
    if (!GitHubApi::onApiOrigin(m_config, asset.apiUrl))
    {
        return cb(base::Error
        {
            Kind::Http,
            "asset URL is not on the configured API host"
        });
    }

    auto prompt = [cb = std::move(cb)](base::Result<HttpResult> r)
    {
        if (!r)
        {
            return cb(r.error());
        }

        if (r->status == 404)
        {
            return cb(base::Error
            {
                Kind::NotFound,
                "asset not found",
                404
            });
        }

        if (r->status != 200)
        {
            return cb(base::Error
            {
                Kind::Http,
                "asset download: HTTP " + std::to_string(r->status),
                r->status
            });
        }

        cb(std::move(r->body));
    };

    HttpGet::run(m_http, assetDownloadRequest(asset), maxBytes, std::move(prompt));
}

void GitHubClient::fetchFile(const RepoRef& repo, const std::string& path, const std::string& ref,
                             const std::string& knownEtag, std::function<void(base::Result<FetchedFile>)> cb,
                             std::int64_t maxBytes)
{
    std::string url = GitHubApi::publicFile(m_config, repo, ref, path);
    std::string encodedPath;

    for (const std::string& seg : base::Text::split(path, '/'))
    {
        if (!seg.empty())
        {
            encodedPath += "/" + GitHubApi::encode(seg);
        }
    }

    if (url.empty())
    {
        url = GitHubApi::url(m_config, GitHubApi::repoPath(repo) + "/contents" + encodedPath) +
              (ref.empty() ? std::string() : "?ref=" + GitHubApi::encode(ref));
    }

    auto callback = [cb = std::move(cb)](base::Result<Answer> r)
    {
        if (!r)
        {
            return cb(r.error());
        }

        FetchedFile file;
        file.etag = r->etag;
        file.notModified = r->status == 304;

        if (!file.notModified)
        {
            file.bytes = std::move(r->body);
        }

        cb(std::move(file));
    };

    apiGet(url, "application/vnd.github.raw", knownEtag, maxBytes, std::move(callback));
}

} // namespace updraft
