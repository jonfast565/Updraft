// +--------------------------------------------------------------------------------------------------+
// | File:        Facts.h                                                                             |
// | Description: What else a system knows about a file or folder.                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <cstdint>
#include <string>

namespace updraft::files
{

// What else a system knows about a file or folder. What it doesn't know is "" or 0.
struct Facts
{
    static constexpr std::size_t kText = 300;

    std::string owner;
    std::string group;
    std::string rights;    // "rw-r--r--", or what Windows calls attributes: "read-only, system"
    std::int64_t made = 0; // milliseconds since 1970
    std::int64_t used = 0;
    std::uint32_t names = 0; // how many names the file has
};

} // namespace updraft::files
