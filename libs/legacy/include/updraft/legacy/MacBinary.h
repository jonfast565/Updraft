// +--------------------------------------------------------------------------------------------------+
// | File:        MacBinary.h                                                                         |
// | Description: A classic Mac file as one plain file (MacBinary II or III): a 128-byte header, the  |
// |              data fork, the resource fork.                                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/legacy/Export.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace updraft::legacy
{

// A classic Mac file as one plain file (MacBinary II or III): a 128-byte header, the data fork, the resource fork. The
// only way to publish a Mac OS 9 application, which is mostly resources, on any server or disk.
struct UPDRAFT_LEGACY_EXPORT MacBinary
{
    static constexpr std::size_t kHeader = 128;

    // four characters each: 'APPL'
    std::uint32_t type = 0;
    std::uint32_t creator = 0;
    bool hasIcons = false; // the Finder flag that says so
    std::uint32_t dataAt = 0;
    std::uint32_t dataSize = 0;
    std::uint32_t resourceAt = 0;
    std::uint32_t resourceSize = 0;

    // From the first 128 bytes; every part must lie inside the file.
    static std::optional<MacBinary> parse(std::string_view header, std::int64_t fileSize, std::string* why);
    // The first 128 bytes of a file with this name that is published so: as MacBinary II. Dates are the Mac's own.
    std::string header(std::string_view name, std::uint32_t created, std::uint32_t changed) const;
    static std::uint16_t crc(std::string_view bytes);

    static std::uint32_t big(std::string_view s, std::size_t at, int bytes);
    static std::int64_t padded(std::int64_t size);

private:
    static void put(std::string& s, std::size_t at, std::uint32_t value, int bytes);
};

} // namespace updraft::legacy
