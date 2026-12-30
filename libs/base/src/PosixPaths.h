// +--------------------------------------------------------------------------------------------------+
// | File:        PosixPaths.h                                                                        |
// | Description: Paths of Linux, macOS, old Mac OS X and Haiku: /usr/lib/a.txt.                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/PathBuilder.h"

namespace updraft::base
{

// Paths of Linux, macOS, old Mac OS X and Haiku: /usr/lib/a.txt.
class PosixPaths : public PathBuilder
{
public:
    PathStyle style() const override { return PathStyle::Posix; }

    std::string_view name() const override { return "posix"; }

    char separator() const override { return '/'; }

    std::string folderOf(std::string_view path) const override;
    bool absolute(std::string_view path) const override;
    std::string problemOf(std::string_view name) const override;
    std::string fromScript(std::string_view path) const override;
    std::string toScript(std::string_view path) const override;

    std::string_view root() const override { return "/"; }
};

} // namespace updraft::base
