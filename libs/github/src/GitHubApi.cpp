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

std::string GitHubApi::publicFile(const GitHubConfig& config, const RepoRef& repo, const std::string& ref,
                                  const std::string& path)
{
    const bool official = url(config, {}) == "https://api.github.com";
    const std::string base =
        config.filesBase.empty() && official ? "https://raw.githubusercontent.com" : config.filesBase;

    if (base.empty() || !config.token.empty())
    {
        return {};
    }

    return base + "/" + encode(repo.owner) + "/" + encode(repo.repo) + "/" +
           (ref.empty() ? "HEAD" : encode(ref, true)) + "/" + encode(path, true);
}

bool GitHubApi::onApiOrigin(const GitHubConfig& config, const std::string& url)
{
    const auto parsedUrl = base::Url::parse(url);
    const auto otherUrl = base::Url::parse(config.apiBase);

    return parsedUrl && otherUrl && base::Url::sameOrigin(*parsedUrl, *otherUrl);
}

io::HttpRequest GitHubApi::request(const GitHubConfig& config, const std::string& url, const std::string& accept)
{
    io::HttpRequest request;
    request.url = url;

    request.setHeader("Accept", accept);
    request.setHeader("User-Agent", config.userAgent);
    request.setHeader("X-GitHub-Api-Version", "2022-11-28");

    if (!config.token.empty() && onApiOrigin(config, url))
    {
        request.setHeader("Authorization", "Bearer " + config.token);
    }

    request.timeoutMs = config.timeoutMs;
    return request;
}

} // namespace updraft
