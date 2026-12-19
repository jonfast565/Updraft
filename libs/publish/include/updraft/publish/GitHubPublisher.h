#pragma once
#include "updraft/base/Result.h"
#include "updraft/publish/Export.h"

#include <cstdint>
#include <string>
#include <string_view>

namespace updraft::publish {

// The write half of the GitHub API that publishing needs, blocking (for the CLI). The token is only ever sent to
// `apiBase`'s origin and to GitHub's official uploads host; it is never logged. Redirects are not followed.
class UPDRAFT_PUBLISH_EXPORT GitHubPublisher {
public:
    struct Config {
        std::string apiBase = "https://api.github.com";   // or GHE: https://ghe.example/api/v3
        std::string token;
        std::string userAgent = "Updraft/0.1";
        int timeoutMs = 600000;                           // inactivity; uploads can be large
    };
    struct Repo { std::string owner, name; };
    struct CreatedRelease { std::int64_t id = 0; std::string tag; std::string uploadUrl; };

    explicit GitHubPublisher(Config config) : m_config(std::move(config)) {}

    base::Result<CreatedRelease> createRelease(const Repo &repo, const std::string &tag, const std::string &title,
                                               const std::string &notes, bool prerelease);
    base::Result<std::int64_t> uploadAsset(const CreatedRelease &release, const std::string &name, std::string_view data);
    // Creates or updates a file via the contents API (reads the current blob sha first so an update cannot clobber
    // a concurrent edit). Returns the new blob sha.
    base::Result<std::string> putFile(const Repo &repo, const std::string &path, const std::string &branch, std::string_view data,
                                      const std::string &message);

    // %XX for everything but unreserved characters (and '/' when `keepSlash`).
    static std::string percentEncode(std::string_view s, bool keepSlash);

private:
    struct Reply { int status = 0; std::string body, netError; };
    Reply send(const std::string &verb, const std::string &url, const std::string &contentType, std::string_view body) const;
    std::string api(const std::string &path) const;
    std::string repoPath(const Repo &repo) const { return "/repos/" + percentEncode(repo.owner, false) + "/" + percentEncode(repo.name, false); }
    static base::Error httpError(const Reply &r, const std::string &what);

    Config m_config;
};

} // namespace updraft::publish
