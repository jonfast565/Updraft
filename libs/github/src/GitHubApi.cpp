#include "updraft/github/GitHubApi.h"

#include "updraft/base/Url.h"
#include "updraft/github/GitHubConfig.h"

namespace updraft
{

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
    const auto a = base::Url::parse(url);
    const auto b = base::Url::parse(config.apiBase);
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

} // namespace updraft
