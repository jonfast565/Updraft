// +--------------------------------------------------------------------------------------------------+
// | File:        Installed.h                                                                         |
// | Description: Something an install left on the computer.                                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <string>
#include <tuple>

namespace updraft::legacy
{

// Something an install left on the computer.
struct Installed
{
    std::string kind; // file | dir | link | reg
    std::string target;
    std::string meta; // a file's SHA-256 when it came from the package, a value's name

    bool operator<(const Installed& o) const
    {
        return std::tie(kind, target, meta) < std::tie(o.kind, o.target, o.meta);
    }
};

} // namespace updraft::legacy
