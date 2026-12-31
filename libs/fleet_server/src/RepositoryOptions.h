// +--------------------------------------------------------------------------------------------------+
// | File:        RepositoryOptions.h                                                                 |
// | Description: What the update folder takes, and how much of it.                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <cstdint>
#include <string>

// What the update folder takes, and how much of it.
struct RepositoryOptions
{
    bool on = false;                               // people may send releases and pictures
    bool follows = false;                          // it takes releases from GitHub (ReleaseFollower.h)
    std::int64_t limit = std::int64_t(100) << 30;  // all of the folder
    std::int64_t keepFree = std::int64_t(2) << 30; // on its disk
    static bool limitFrom(const std::string& gib, RepositoryOptions* o);
    static std::string problem(const RepositoryOptions& o, const std::string& updates,
                               const std::string& rootFile); // "" when they go together
};
