#include "updraft/github/ReleaseSource.h"

#include "GitHubSource.h"
#include "HttpSource.h"
#include "updraft/base/Url.h"

namespace updraft
{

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
