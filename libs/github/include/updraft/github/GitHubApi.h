// +--------------------------------------------------------------------------------------------------+
// | File:        GitHubApi.h                                                                         |
// | Description: The request every GitHub call starts from: API headers, and the token only when     |
// |              `url` is on the API's own origin.                                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/github/Export.h"
#include "updraft/github/GitHubConfig.h"
#include "updraft/github/RepoRef.h"
#include "updraft/io/HttpRequest.h"

#include <string>

namespace updraft
{

// The request every GitHub call starts from: API headers, and the token only when `url` is on the API's own origin.
class UPDRAFT_GITHUB_EXPORT GitHubApi
{
public:
    static io::HttpRequest request(const GitHubConfig& config, const std::string& url, const std::string& accept);
    static std::string url(const GitHubConfig& config, const std::string& path); // apiBase + path
    static bool onApiOrigin(const GitHubConfig& config, const std::string& url);
    // Where a file of a public repository is for everybody; "" when that is not known, or with a token.
    static std::string publicFile(const GitHubConfig& config, const RepoRef& repo, const std::string& ref,
                                  const std::string& path);
    static std::string repoPath(const RepoRef& repo);                      // "/repos/<owner>/<repo>", encoded
    static std::string encode(std::string_view s, bool keepSlash = false); // all but unreserved characters as %XX
};

} // namespace updraft
