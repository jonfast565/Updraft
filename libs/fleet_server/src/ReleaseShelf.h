// +--------------------------------------------------------------------------------------------------+
// | File:        ReleaseShelf.h                                                                      |
// | Description: The releases in the update folder: what there is, who approved it, and whether the  |
// |              policy still names it.                                                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/base/Time.h"
#include "updraft/model/Trust.h"

#include <cstdint>
#include <filesystem>
#include <optional>
#include <set>
#include <string>
#include <utility>

// The releases in the update folder: what there is, who approved it, and whether the policy still names it.
class ReleaseShelf
{
public:
    using Json = updraft::base::Json;
    using TimePoint = updraft::base::TimePoint;
    static constexpr std::size_t kMaxReleases = 2000;
    static constexpr std::size_t kMaxManifest = 1 << 20;

    void open(const std::string& folder) { m_folder = folder; }

    std::set<std::pair<std::string, std::string>> all() const; // product and tag
    Json describe(const std::string& product, const std::string& tag, const Json& policy, const updraft::Trust& trust,
                  TimePoint now) const;
    Json policy() const;

    std::string releaseOf(const std::string& product, const std::string& tag) const
    {
        return m_folder + "/releases/" + product + "/" + tag;
    }

    static std::int64_t bytesIn(const std::string& folder);

private:
    // Whose certificate the release goes by, nullopt = nobody's in the trust file.
    static std::optional<std::string> approverOf(const updraft::Trust& trust, const std::string& manifest,
                                                 const std::string& signature);
    static void findTags(const std::filesystem::path& product, std::set<std::pair<std::string, std::string>>* found);
    static bool names(const Json& policy, const std::string& product, const std::string& version);

    std::string m_folder;
};
