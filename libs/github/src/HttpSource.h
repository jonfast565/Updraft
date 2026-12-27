// +--------------------------------------------------------------------------------------------------+
// | File:        HttpSource.h                                                                        |
// | Description: The class HttpSource                                                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Url.h"
#include "updraft/github/ReleaseSource.h"

namespace updraft
{

class HttpSource final : public ReleaseSource
{
    using Kind = base::Error::Kind;

public:
    HttpSource(std::string base, std::string auth, io::HttpClient& http, std::string ua);

    std::string describe() const override
    {
        const auto u = base::Url::parse(m_base);
        return u ? u->scheme() + "://" + u->host() + (u->port() > 0 ? ":" + std::to_string(u->port()) : "") + u->path()
                 : m_base;
    }

    io::HttpRequest downloadRequest(const std::string& url) const override;

    void fetchPolicyFile(const std::string& path, const std::string& etag, Done<FetchedFile> cb) override;

    void releaseByTag(const std::string& product, const RepoRef&, const std::string& tag, Done<Release> cb) override;

    void fetchAsset(const ReleaseAsset& asset, Done<std::string> cb, std::int64_t maxBytes) override;

private:
    bool sameOrigin(const std::string& url) const
    {
        const auto a = base::Url::parse(url);
        const auto b = base::Url::parse(m_base);
        return a && b && base::Url::sameOrigin(*a, *b);
    }

    // The index is unsigned: it names files, it never supplies a URL.
    base::Result<Release> parseIndex(const std::string& body, const std::string& product, const std::string& tag) const;

    std::string m_base;
    std::string m_basePath;
    std::string m_auth;
    io::HttpClient& m_http;
    std::string m_ua;
};

} // namespace updraft
