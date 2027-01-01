// +--------------------------------------------------------------------------------------------------+
// | File:        Item.h                                                                              |
// | Description: A file or folder that travels: its name below the place it goes to.                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/files/Export.h"

#include <cstdint>
#include <string>

namespace updraft::files
{

// A file or folder that travels: its name below the place it goes to.
struct UPDRAFT_FILES_EXPORT Item
{
    static constexpr std::size_t kMost = 100'000; // in one operation

    std::string path; // "docs/a.txt"
    bool folder = false;
    std::uint64_t size = 0;
    std::int64_t changed = 0;

    bool operator==(const Item&) const = default;

    bool valid() const;
};

} // namespace updraft::files
