#include "updraft/github/GitHubClient.h"

#include "HttpGet.h"
#include "updraft/base/Json.h"
#include "updraft/base/Text.h"
#include "updraft/base/Url.h"

namespace updraft
{

using base::Json;
using Kind = base::Error::Kind;

RepoRef RepoRef::parse(std::string_view s)
{
    const auto parts = base::Text::split(s, '/');

    if (parts.size() != 2)
    {
        return {};
    }

    return { base::Text::trimmed(parts[0]), base::Text::trimmed(parts[1]) };
}

const ReleaseAsset* Release::asset(std::string_view n) const
{
    for (const auto& a : assets)
    {
        if (a.name == n)
        {
            return &a;
        }
    }

    return nullptr;
}

// ---------------------------------------------------------------- requests

std::string GitHubApi::encode(std::string_view s, bool keepSlash)
{
    return base::Url::percentEncode(s, keepSlash);
}

std::string GitHubApi::url(const GitHubConfig& config, const std::string& path)
{
    std::string base = config.apiBase;

    while (!base.empty() && base.back() == '/')
    {
        base.pop_back();
    }

    return base + path;
}

std::string GitHubApi::repoPath(const RepoRef& repo)
{
    return "/repos/" + encode(repo.owner) + "/" + encode(repo.repo);
}

bool GitHubApi::onApiOrigin(const GitHubConfig& config, const std::string& url)
{
    const auto a = base::Url::parse(url), b = base::Url::parse(config.apiBase);
    return a && b && base::Url::sameOrigin(*a, *b);
}

io::HttpRequest GitHubApi::request(const GitHubConfig& config, const std::string& url, const std::string& accept)
{
    io::HttpRequest r;
    r.url = url;
    r.setHeader("Accept", accept);
    r.setHeader("User-Agent", config.userAgent);
    r.setHeader("X-GitHub-Api-Version", "2022-11-28");

    if (!config.token.empty() && onApiOrigin(config, url))
    {
        r.setHeader("Authorization", "Bearer " + config.token);
    }

    r.timeoutMs = config.timeoutMs;
    return r;
}

// ---------------------------------------------------------------- client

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

    base::Error e
    {
        Kind::RateLimited,
        "GitHub API rate limit exhausted until " + base::Time::toIso(*m_rateLimit.reset)
    };

    e.retryAfter = m_rateLimit.reset;
    return e;
}

// The error a status stands for, or nullopt for 200 and 304.
std::optional<base::Error> GitHubClient::failure(const Answer& a, const RateLimit& limit)
{
    if (a.status == 403 || a.status == 429)
    {
        const std::optional<base::TimePoint> retry = limit.remaining == 0 ? limit.reset : std::nullopt;
        if (retry || a.status == 429)
        {
            base::Error e
            {
                Kind::RateLimited,
                "GitHub API rate limited",
                a.status
            };

            e.retryAfter = retry;
            return e;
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
        base::Text::trimmed("HTTP " + std::to_string(a.status) + " " + msg),
        a.status
    };
}

void GitHubClient::apiGet(const std::string& url, const std::string& accept, const std::string& etag,
                          std::int64_t maxBytes, std::function<void(base::Result<Answer>)> cb)
{
    if (const auto limited = rateLimited())
    {
        return cb(*limited);
    }

    io::HttpRequest req = GitHubApi::request(m_config, url, accept);

    if (!etag.empty())
    {
        req.setHeader("If-None-Match", etag);
    }

    HttpGet::run(m_http, std::move(req), maxBytes,
                 [this, cb = std::move(cb)](base::Result<HttpResult> r)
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

                     Answer a
                     {
                         r->status,
                         std::move(r->body),
                         r->header("ETag")
                     };

                     if (a.status == 403 || a.status == 429)
                     {
                         if (const std::string ra = r->header("Retry-After"); !ra.empty())
                         {
                             base::Error e
                             {
                                 Kind::RateLimited,
                                 "GitHub API rate limited",
                                 a.status
                             };

                             e.retryAfter = base::Time::now() + std::chrono::seconds(std::atoll(ra.c_str()));
                             return cb(e);
                         }
                     }

                     if (const auto e = failure(a, m_rateLimit))
                     {
                         return cb(*e);
                     }

                     cb(std::move(a));
                 });
}

std::optional<Release> GitHubClient::parseRelease(const Json& o)
{
    if (!o.isObject() || !o.contains("id") || !o.contains("tag_name"))
    {
        return std::nullopt;
    }

    Release r;
    r.id = o["id"].asInt();
    r.tag = o["tag_name"].asString();
    r.name = o["name"].asString();
    r.draft = o["draft"].asBool();
    r.prerelease = o["prerelease"].asBool();
    r.publishedAt = base::Time::parseIso(o["published_at"].asString());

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

        r.assets.push_back(std::move(asset));
    }

    return r;
}

void GitHubClient::releaseByTag(const RepoRef& repo, const std::string& tag,
                                std::function<void(base::Result<Release>)> cb)
{
    const std::string url =
        GitHubApi::url(m_config, GitHubApi::repoPath(repo) + "/releases/tags/" + GitHubApi::encode(tag));
    const auto cached = m_etagCache.find(url);
    apiGet(url, "application/vnd.github+json", cached == m_etagCache.end() ? std::string() : cached->second.etag,
           m_config.maxJsonBytes,
           [this, url, cb = std::move(cb)](base::Result<Answer> r)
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

               const auto doc = Json::parse(body);
               auto rel = doc ? parseRelease(*doc) : std::nullopt;

               if (!rel)
               {
                   return cb(base::Error
                   {
                       Kind::Parse,
                       "release: malformed JSON"
                   });
               }

               cb(std::move(*rel));
           });
}

io::HttpRequest GitHubClient::assetDownloadRequest(const std::string& assetApiUrl) const
{
    return GitHubApi::request(m_config, assetApiUrl, "application/octet-stream"); // the token only on the API's origin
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

    HttpGet::run(m_http, assetDownloadRequest(asset.apiUrl), maxBytes,
                 [cb = std::move(cb)](base::Result<HttpResult> r)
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
                         return cb(
                             base::Error
                             {
                                 Kind::Http,
                                 "asset download: HTTP " + std::to_string(r->status),
                                 r->status
                             });
                     }

                     cb(std::move(r->body));
                 });
}

void GitHubClient::fetchFile(const RepoRef& repo, const std::string& path, const std::string& ref,
                             const std::string& knownEtag, std::function<void(base::Result<FetchedFile>)> cb,
                             std::int64_t maxBytes)
{
    std::string encodedPath;

    for (const std::string& seg : base::Text::split(path, '/'))
    {
        if (!seg.empty())
        {
            encodedPath += "/" + GitHubApi::encode(seg);
        }
    }

    std::string url = GitHubApi::url(m_config, GitHubApi::repoPath(repo) + "/contents" + encodedPath);

    if (!ref.empty())
    {
        url += "?ref=" + GitHubApi::encode(ref);
    }

    apiGet(url, "application/vnd.github.raw", knownEtag, maxBytes,
           [cb = std::move(cb)](base::Result<Answer> r)
           {
               if (!r)
               {
                   return cb(r.error());
               }

               FetchedFile f;
               f.etag = r->etag;
               f.notModified = r->status == 304;

               if (!f.notModified)
               {
                   f.bytes = std::move(r->body);
               }

               cb(std::move(f));
           });
}

} // namespace updraft
