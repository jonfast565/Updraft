// +--------------------------------------------------------------------------------------------------+
// | File:        HttpSource.h                                                                        |
// | Description: The class HttpSource                                                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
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
        const auto url = base::Url::parse(m_base);

        return url ? url->scheme() + "://" + url->host() + (url->port() > 0 ? ":" + std::to_string(url->port()) : "") +
                         url->path()
                   : m_base;
    }

    using ReleaseSource::downloadRequest;
    io::HttpRequest downloadRequest(const std::string& url) const override;

    void fetchPolicyFile(const std::string& path, const std::string& etag, Done<FetchedFile> cb) override;

    void releaseByTag(const std::string& product, const RepoRef&, const std::string& tag, Done<Release> cb) override;

    void fetchAsset(const ReleaseAsset& asset, Done<std::string> cb, std::int64_t maxBytes) override;

private:
    bool sameOrigin(const std::string& url) const
    {
        const auto asked = base::Url::parse(url);
        const auto own = base::Url::parse(m_base);

        return asked && own && base::Url::sameOrigin(*asked, *own);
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
