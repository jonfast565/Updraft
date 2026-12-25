#pragma once
#include "updraft/legacy/Export.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace updraft::legacy {

// A classic Mac file as one plain file (MacBinary II or III): a 128-byte header, the data fork, the resource fork. The
// only way to publish a Mac OS 9 application, which is mostly resources, on any server or disk.
struct UPDRAFT_LEGACY_EXPORT MacBinary {
    static constexpr std::size_t kHeader = 128;

    std::uint32_t type = 0, creator = 0;   // four characters each: 'APPL'
    bool hasIcons = false;                 // the Finder flag that says so
    std::uint32_t dataAt = 0, dataSize = 0, resourceAt = 0, resourceSize = 0;

    // From the first 128 bytes; every part must lie inside the file.
    static std::optional<MacBinary> parse(std::string_view header, std::int64_t fileSize, std::string *why);
    static std::uint16_t crc(std::string_view bytes);
};

} // namespace updraft::legacy
