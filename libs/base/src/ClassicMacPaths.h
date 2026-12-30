// +--------------------------------------------------------------------------------------------------+
// | File:        ClassicMacPaths.h                                                                   |
// | Description: Paths of System 6 to Mac OS 9: Macintosh HD:Folder:a.txt.                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/PathBuilder.h"

namespace updraft::base
{

// Paths of System 6 to Mac OS 9: Macintosh HD:Folder:a.txt.
class ClassicMacPaths : public PathBuilder
{
public:
    PathStyle style() const override { return PathStyle::Classic; }

    std::string_view name() const override { return "classic"; }

    char separator() const override { return ':'; }

    std::string folderOf(std::string_view path) const override;
    bool absolute(std::string_view path) const override;
    std::string problemOf(std::string_view name) const override;
    std::string fromScript(std::string_view path) const override;
    std::string toScript(std::string_view path) const override;
};

} // namespace updraft::base
