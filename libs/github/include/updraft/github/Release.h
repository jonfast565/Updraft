#pragma once
#include "updraft/base/Time.h"
#include "updraft/github/Export.h"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft {

struct UPDRAFT_GITHUB_EXPORT RepoRef {
    std::string owner;
    std::string repo;
    static RepoRef parse(std::string_view ownerSlashRepo);   // "org/app"; empty when not exactly two non-empty parts
    std::string toString() const { return owner + "/" + repo; }
    bool isValid() const { return !owner.empty() && !repo.empty(); }
};

struct UPDRAFT_GITHUB_EXPORT ReleaseAsset {
    std::int64_t id = 0;
    std::string name;
    std::int64_t size = 0;
    std::string contentType;
    std::string apiUrl;               // .../releases/assets/{id}; use with Accept: application/octet-stream
    std::string browserDownloadUrl;   // public repos only
};

struct UPDRAFT_GITHUB_EXPORT Release {
    std::int64_t id = 0;
    std::string tag;
    std::string name;
    bool draft = false;
    bool prerelease = false;
    std::optional<base::TimePoint> publishedAt;
    std::vector<ReleaseAsset> assets;

    const ReleaseAsset *asset(std::string_view name) const;
};

struct UPDRAFT_GITHUB_EXPORT RateLimit {
    int limit = -1;       // -1 = unknown
    int remaining = -1;
    std::optional<base::TimePoint> reset;
};

struct UPDRAFT_GITHUB_EXPORT FetchedFile {
    std::string bytes;
    std::string etag;
    bool notModified = false;   // the server answered 304 to the supplied ETag; bytes empty
};

} // namespace updraft
