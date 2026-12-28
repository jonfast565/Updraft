// +--------------------------------------------------------------------------------------------------+
// | File:        GitHubConfig.h                                                                      |
// | Description: Where GitHub's API is, with which token, and how long and how large an answer may   |
// |              be.                                                                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/github/Export.h"

#include <cstdint>
#include <string>

namespace updraft
{

struct UPDRAFT_GITHUB_EXPORT GitHubConfig
{
    std::string apiBase = "https://api.github.com"; // or GHE: https://ghe.example/api/v3
    std::string token;                              // optional; required for private repos
    // Where the files of public repositories are, which don't count against the API's limit; "" = as goes with apiBase.
    std::string filesBase = {};
    std::string userAgent = "Updraft/0.1";
    int timeoutMs = 30000;
    std::int64_t maxJsonBytes = 8 * 1024 * 1024;
};

} // namespace updraft
