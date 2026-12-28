// +--------------------------------------------------------------------------------------------------+
// | File:        GitHubPublisher.h                                                                   |
// | Description: The write half of the GitHub API that publishing needs, blocking (for the CLI).     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Error.h"
#include "updraft/base/Json.h"
#include "updraft/base/Result.h"
#include "updraft/github/GitHubConfig.h"
#include "updraft/github/ReleaseAsset.h"
#include "updraft/github/ReleaseDocuments.h"
#include "updraft/publish/Export.h"

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::publish
{

// The write half of the GitHub API that publishing needs, blocking (for the CLI). The token is only ever sent to
// `apiBase`'s origin and to GitHub's official uploads host; it is never logged. Redirects are not followed.
class UPDRAFT_PUBLISH_EXPORT GitHubPublisher
{
public:
    struct Config
    {
        std::string apiBase = "https://api.github.com"; // or GHE: https://ghe.example/api/v3
        std::string token;
        std::string userAgent = "Updraft/0.1";
        int timeoutMs = 600000; // inactivity; uploads can be large
    };

    struct Repo
    {
        std::string owner;
        std::string name;
    };

    struct CreatedRelease
    {
        std::int64_t id = 0;
        std::string tag;
        std::string uploadUrl;
    };

    explicit GitHubPublisher(Config config)
        : m_config(std::move(config))
    {}

    base::Result<CreatedRelease> createRelease(const Repo& repo, const std::string& tag, const std::string& title,
                                               const std::string& notes, bool prerelease);
    base::Result<std::int64_t> uploadAsset(const CreatedRelease& release, const std::string& name,
                                           std::string_view data);
    // Creates or updates a file via the contents API (reads the current blob sha first so an update cannot clobber
    // a concurrent edit). Returns the new blob sha.
    base::Result<std::string> putFile(const Repo& repo, const std::string& path, const std::string& branch,
                                      std::string_view data, const std::string& message);
    // A file as it is on `branch`; nullopt inside a good answer when there is none.
    base::Result<std::optional<std::string>> readFile(const Repo& repo, const std::string& path,
                                                      const std::string& branch) const;

    struct Manifest
    {
        std::string tag;
        std::string manifest;
        std::string signature;
    };

    // The signed manifests of every release of a repository, drafts left out.
    base::Result<std::vector<Manifest>> manifests(const Repo& repo) const;

    struct Upload
    {
        std::string tag;
        std::string title;
        std::string notes;
        bool prerelease = false;
        std::vector<std::string> files;
        std::string manifest;
        std::string signature;
        std::string manifestName = ReleaseDocuments::kManifest; // its product's own in a release with several
    };

    // A whole release: the files, then the manifest and its signature last, so that no machine sees a release before
    // its files.
    base::Result<CreatedRelease> publishRelease(const Repo& repo, const Upload& u,
                                                const std::function<void(const std::string&)>& step);

private:
    struct Reply
    {
        int status = 0;
        std::string body;
        std::string netError;
    };

    Reply send(const std::string& verb, const std::string& url, const std::string& contentType,
               std::string_view body) const;
    base::Result<std::string> asset(const ReleaseAsset& a) const;
    // Adds the signed manifests of one page of releases; the error that stopped it, if any.
    std::optional<base::Error> addManifests(const base::Json& page, std::vector<Manifest>* out) const;
    std::optional<base::Error> addManifest(const std::string& tag, const ReleaseDocuments& found,
                                           std::vector<Manifest>* out) const;
    std::string api(const std::string& path) const;
    static std::string repoPath(const Repo& repo);
    GitHubConfig apiConfig() const;
    static base::Error httpError(const Reply& r, const std::string& what);

    Config m_config;
};

} // namespace updraft::publish
