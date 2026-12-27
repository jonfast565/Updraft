#include "HttpSource.h"

#include "HttpGet.h"
#include "HttpResult.h"
#include "updraft/base/Json.h"
#include "updraft/base/Url.h"

namespace updraft
{

HttpSource::HttpSource(std::string base, std::string auth, io::HttpClient& http, std::string ua)
    : m_base(std::move(base)),
      m_auth(std::move(auth)),
      m_http(http),
      m_ua(std::move(ua))
{
    if (m_base.empty() || m_base.back() != '/')
    {
        m_base += '/';
    }

    if (const auto url = base::Url::parse(m_base))
    {
        m_basePath = url->path();
    }
}

io::HttpRequest HttpSource::downloadRequest(const std::string& url) const
{
    io::HttpRequest request;
    request.url = url;
    request.setHeader("User-Agent", m_ua);
    request.timeoutMs = 30000;

    if (!m_auth.empty() && sameOrigin(url))
    {
        request.setHeader("Authorization", m_auth);
    }

    return request;
}

void HttpSource::fetchPolicyFile(const std::string& path, const std::string& etag, Done<FetchedFile> cb)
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

    io::HttpRequest request = downloadRequest(StaticLayout::under(m_base, path));

    if (!etag.empty())
    {
        request.setHeader("If-None-Match", etag);
    }

    auto prompt = [cb = std::move(cb), path](base::Result<HttpResult> res)
    {
        if (!res)
        {
            return cb(res.error());
        }

        FetchedFile file;
        file.etag = res->header("ETag");

        if (res->status == 304)
        {
            file.notModified = true;
            return cb(std::move(file));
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

        file.bytes = std::move(res->body);
        cb(std::move(file));
    };

    HttpGet::run(m_http, std::move(request), 4 * 1024 * 1024, std::move(prompt));
}

void HttpSource::releaseByTag(const std::string& product, const RepoRef&, const std::string& tag, Done<Release> cb)
{
    if (!StaticLayout::validSegment(product) || !StaticLayout::validSegment(tag))
    {
        return cb(
            base::Error
            {
                Kind::Parse,
                "'" + product + "' / '" + tag + "' cannot be used in an update server path"
            });
    }

    const std::string index = StaticLayout::assetUrl(m_base, product, tag, "index.json");
    auto prompt = [this, cb = std::move(cb), product, tag](base::Result<HttpResult> res)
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
            return cb(base::Error
            {
                Kind::Http,
                "release index: HTTP " + std::to_string(res->status),
                res->status
            });
        }

        cb(parseIndex(res->body, product, tag));
    };

    HttpGet::run(m_http, downloadRequest(index), 1024 * 1024, std::move(prompt));
}

void HttpSource::fetchAsset(const ReleaseAsset& asset, Done<std::string> cb, std::int64_t maxBytes)
{
    const auto url = base::Url::parse(asset.apiUrl);
    // both paths as encoded: the base was encoded by its owner, asset URLs by StaticLayout
    if (!url || !sameOrigin(asset.apiUrl) || url->path().rfind(m_basePath, 0) != 0)
    {
        return cb(base::Error
        {
            Kind::Http,
            "asset URL is not on the update server"
        });
    }

    HttpGet::run(m_http, downloadRequest(asset.apiUrl), maxBytes,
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
                         return cb(
                             base::Error
                             {
                                 Kind::Http,
                                 name + ": HTTP " + std::to_string(res->status),
                                 res->status
                             });
                     }

                     cb(std::move(res->body));
                 });
}

base::Result<Release> HttpSource::parseIndex(const std::string& body, const std::string& product,
                                             const std::string& tag) const
{
    std::string why;
    const auto doc = base::Json::parse(body, &why);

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
    for (const base::Json& a : (*doc)["assets"].array())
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

} // namespace updraft
