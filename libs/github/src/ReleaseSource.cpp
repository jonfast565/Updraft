#include "updraft/github/ReleaseSource.h"

#include "HttpGet.h"
#include "updraft/base/Json.h"
#include "updraft/base/Url.h"

namespace updraft
{

using base::Json;
using Kind = base::Error::Kind;

namespace
{

// ---------------------------------------------------------------- GitHub

class GitHubSource final : public ReleaseSource
{
public:
    GitHubSource(GitHubClient& c, RepoRef policyRepo, std::string policyRef)
        : m_c(c),
          m_repo(std::move(policyRepo)),
          m_ref(std::move(policyRef))
    {}

    std::string describe() const override { return "GitHub " + m_repo.toString(); }

    void fetchPolicyFile(const std::string& path, const std::string& etag, Done<FetchedFile> cb) override
    {
        m_c.fetchFile(m_repo, path, m_ref, etag, std::move(cb));
    }

    void releaseByTag(const std::string&, const RepoRef& repo, const std::string& tag, Done<Release> cb) override
    {
        m_c.releaseByTag(repo, tag, std::move(cb));
    }

    void fetchAsset(const ReleaseAsset& a, Done<std::string> cb, std::int64_t maxBytes) override
    {
        m_c.fetchAsset(a, std::move(cb), maxBytes);
    }

    io::HttpRequest downloadRequest(const std::string& url) const override { return m_c.assetDownloadRequest(url); }

private:
    GitHubClient& m_c;
    RepoRef m_repo;
    std::string m_ref;
};

// ---------------------------------------------------------------- static host (https / file)

class HttpSource final : public ReleaseSource
{
public:
    HttpSource(std::string base, std::string auth, io::HttpClient& http, std::string ua)
        : m_base(std::move(base)),
          m_auth(std::move(auth)),
          m_http(http),
          m_ua(std::move(ua))
    {
        if (m_base.empty() || m_base.back() != '/')
        {
            m_base += '/';
        }

        if (const auto u = base::Url::parse(m_base))
        {
            m_basePath = u->path();
        }
    }

    std::string describe() const override
    {
        const auto u = base::Url::parse(m_base);
        return u ? u->scheme() + "://" + u->host() + (u->port() > 0 ? ":" + std::to_string(u->port()) : "") + u->path()
                 : m_base;
    }

    io::HttpRequest downloadRequest(const std::string& url) const override
    {
        io::HttpRequest r;
        r.url = url;
        r.setHeader("User-Agent", m_ua);
        r.timeoutMs = 30000;

        if (!m_auth.empty() && sameOrigin(url))
        {
            r.setHeader("Authorization", m_auth);
        }

        return r;
    }

    void fetchPolicyFile(const std::string& path, const std::string& etag, Done<FetchedFile> cb) override
    {
        if (path.empty() || path.find("..") != std::string::npos || path.front() == '/' ||
            path.find_first_of("?#") != std::string::npos)
        {
            return cb(base::Error
            {
                Kind::Parse,
                "policy path '" + path + "' is not a relative path"
            });
        }

        io::HttpRequest r = downloadRequest(StaticLayout::under(m_base, path));

        if (!etag.empty())
        {
            r.setHeader("If-None-Match", etag);
        }

        HttpGet::run(
            m_http, std::move(r), 4 * 1024 * 1024,
            [cb = std::move(cb), path](base::Result<HttpResult> res)
            {
                if (!res)
                {
                    return cb(res.error());
                }

                FetchedFile f;
                f.etag = res->header("ETag");

                if (res->status == 304)
                {
                    f.notModified = true;
                    return cb(std::move(f));
                }

                if (res->status == 404)
                {
                    return cb(base::Error
                    {
                        Kind::NotFound,
                        path + " not found on the update server",
                        404
                    });
                }

                if (res->status != 200)
                {
                    return cb(base::Error
                    {
                        Kind::Http,
                        path + ": HTTP " + std::to_string(res->status),
                        res->status
                    });
                }

                f.bytes = std::move(res->body);
                cb(std::move(f));
            });
    }

    void releaseByTag(const std::string& product, const RepoRef&, const std::string& tag, Done<Release> cb) override
    {
        if (!StaticLayout::validSegment(product) || !StaticLayout::validSegment(tag))
        {
            return cb(base::Error
            {
                Kind::Parse,
                "'" + product + "' / '" + tag + "' cannot be used in an update server path"
            });
        }

        const std::string index = StaticLayout::assetUrl(m_base, product, tag, "index.json");
        HttpGet::run(
            m_http, downloadRequest(index), 1024 * 1024,
            [this, cb = std::move(cb), product, tag](base::Result<HttpResult> res)
            {
                if (!res)
                {
                    return cb(res.error());
                }

                if (res->status == 404)
                {
                    return cb(base::Error
                    {
                        Kind::NotFound,
                        "release " + tag + " of " + product + " not found on the update server",
                        404
                    });
                }

                if (res->status != 200)
                {
                    return cb(
                        base::Error
                        {
                            Kind::Http,
                            "release index: HTTP " + std::to_string(res->status),
                            res->status
                        });
                }

                cb(parseIndex(res->body, product, tag));
            });
    }

    void fetchAsset(const ReleaseAsset& asset, Done<std::string> cb, std::int64_t maxBytes) override
    {
        const auto u = base::Url::parse(asset.apiUrl);
        // both paths as encoded: the base was encoded by its owner, asset URLs by StaticLayout
        if (!u || !sameOrigin(asset.apiUrl) || u->path().rfind(m_basePath, 0) != 0)
        {
            return cb(base::Error
            {
                Kind::Http,
                "asset URL is not on the update server"
            });
        }

        HttpGet::run(
            m_http, downloadRequest(asset.apiUrl), maxBytes,
            [cb = std::move(cb), name = asset.name](base::Result<HttpResult> res)
            {
                if (!res)
                {
                    return cb(res.error());
                }

                if (res->status == 404)
                {
                    return cb(base::Error
                    {
                        Kind::NotFound,
                        name + " not found",
                        404
                    });
                }

                if (res->status != 200)
                {
                    return cb(base::Error
                    {
                        Kind::Http,
                        name + ": HTTP " + std::to_string(res->status),
                        res->status
                    });
                }

                cb(std::move(res->body));
            });
    }

private:
    bool sameOrigin(const std::string& url) const
    {
        const auto a = base::Url::parse(url), b = base::Url::parse(m_base);
        return a && b && base::Url::sameOrigin(*a, *b);
    }

    // The index is unsigned: it names files, it never supplies a URL.
    base::Result<Release> parseIndex(const std::string& body, const std::string& product, const std::string& tag) const
    {
        std::string why;
        const auto doc = Json::parse(body, &why);

        if (!doc || !doc->isObject())
        {
            return base::Error
            {
                Kind::Parse,
                "release index is not JSON: " + (why.empty() ? "not an object" : why)
            };
        }

        if ((*doc)["tag"].asString() != tag)
        {
            return base::Error
            {
                Kind::Parse,
                "release index is for '" + (*doc)["tag"].asString() + "', not '" + tag + "'"
            };
        }

        Release rel;
        rel.tag = rel.name = tag;
        rel.publishedAt = base::Time::parseIso((*doc)["published"].asString());

        std::int64_t id = 1;
        for (const Json& a : (*doc)["assets"].array())
        {
            const std::string& name = a["name"].asString();

            if (!StaticLayout::validSegment(name))
            {
                return base::Error
                {
                    Kind::Parse,
                    "release index lists an invalid asset name '" + name + "'"
                };
            }

            ReleaseAsset ra;
            ra.id = id++;
            ra.name = name;
            ra.size = a["size"].isNumber() ? std::int64_t(a["size"].asNumber()) : -1;
            ra.apiUrl = ra.browserDownloadUrl = StaticLayout::assetUrl(m_base, product, tag, name);
            rel.assets.push_back(std::move(ra));
        }

        return rel;
    }

    std::string m_base;
    std::string m_basePath;
    std::string m_auth;
    io::HttpClient& m_http;
    std::string m_ua;
};

} // namespace

std::unique_ptr<ReleaseSource> ReleaseSource::gitHub(GitHubClient& client, const RepoRef& policyRepo,
                                                     const std::string& policyRef)
{
    return std::make_unique<GitHubSource>(client, policyRepo, policyRef);
}

std::unique_ptr<ReleaseSource> ReleaseSource::staticHost(std::string base, std::string authorization,
                                                         io::HttpClient& http, std::string userAgent)
{
    return std::make_unique<HttpSource>(std::move(base), std::move(authorization), http, std::move(userAgent));
}

} // namespace updraft
