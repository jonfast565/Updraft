// +--------------------------------------------------------------------------------------------------+
// | File:        RepoRef.h                                                                           |
// | Description: A GitHub repository as owner and name, read from "owner/repo".                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/github/Export.h"

#include <string>
#include <string_view>

namespace updraft
{

struct UPDRAFT_GITHUB_EXPORT RepoRef
{
    std::string owner;
    std::string repo;
    static RepoRef parse(std::string_view ownerSlashRepo); // "org/app"; empty when not exactly two non-empty parts

    std::string toString() const { return owner + "/" + repo; }

    bool isValid() const { return !owner.empty() && !repo.empty(); }
};

} // namespace updraft
