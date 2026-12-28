// +--------------------------------------------------------------------------------------------------+
// | File:        GitHubSource.h                                                                      |
// | Description: The class GitHubSource                                                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/github/ReleaseSource.h"

namespace updraft
{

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

    io::HttpRequest downloadRequest(const ReleaseAsset& a) const override { return m_c.assetDownloadRequest(a); }

private:
    GitHubClient& m_c;
    RepoRef m_repo;
    std::string m_ref;
};

} // namespace updraft
