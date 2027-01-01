// +--------------------------------------------------------------------------------------------------+
// | File:        Entry.h                                                                             |
// | Description: One name in a folder, as the disk has it.                                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/files/Export.h"

#include <cstdint>
#include <string>

namespace updraft::files
{

// One name in a folder, as the disk has it. A link is a link: what it leads to is only told.
struct UPDRAFT_FILES_EXPORT Entry
{
    enum class Kind : std::uint8_t
    {
        File,
        Folder,
        Link,
        Other, // a device, a pipe: shown, and nothing more
        Volume
    };

    // Which file it is, whatever it is called. Both 0: the system can't tell.
    struct Id
    {
        std::uint64_t volume = 0;
        std::uint64_t file = 0;

        bool operator==(const Id&) const = default;

        bool known() const { return volume != 0 || file != 0; }
    };

    std::string name;
    std::string target; // of a link
    Kind kind = Kind::Other;
    std::uint64_t size = 0;
    std::int64_t changed = 0; // milliseconds since 1970, 0 = not known
    bool hidden = false;
    bool usable = true; // false: its name can't be written as text, so it can't be named either
    Id id;
};

} // namespace updraft::files
