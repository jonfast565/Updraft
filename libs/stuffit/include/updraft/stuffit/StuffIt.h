// +--------------------------------------------------------------------------------------------------+
// | File:        StuffIt.h                                                                           |
// | Description: A StuffIt archive (.sit), as Mac programs were packed until about 2005: files with  |
// |              both of their forks, in folders.                                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/stuffit/Export.h"
#include "updraft/stuffit/Stream.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace updraft::legacy
{

// A StuffIt archive (.sit), as Mac programs were packed until about 2005: files with both of their forks, in folders.
// Our own reader for the layout of StuffIt 1.5 to 4 and that of StuffIt 5 to 7. It reads forwards only and trusts
// nothing it reads.
class UPDRAFT_STUFFIT_EXPORT StuffIt
{
public:
    struct Entry
    {
        std::vector<std::string> path; // the folders, then its own name; in the archive's characters (MacRoman)
        bool folder = false;
        // four characters each: 'APPL'
        std::uint32_t type = 0;
        std::uint32_t creator = 0;
        std::uint16_t finderFlags = 0;
        std::uint32_t modified = 0; // seconds since 1904, local time
                                    // unpacked
        std::uint32_t dataSize = 0;
        std::uint32_t resourceSize = 0;
    };
    enum class Fork
    {
        Resource,
        Data
    };

    // Who writes the files. Folders come before what is in them; a file is begun, then its resource fork and its data
    // fork are opened when they are not empty, then it is ended.
    class UPDRAFT_STUFFIT_EXPORT Sink
    {
    public:
        virtual ~Sink() = default;
        virtual std::string begin(const Entry& entry) = 0;                        // "" or why it cannot be written
        virtual std::unique_ptr<Stream> fork(const Entry& entry, Fork which) = 0; // null when it cannot be written
        virtual std::string end(const Entry& entry) = 0;
    };

    struct Limits
    {
        int entries = 20000;
        std::uint64_t bytes = 2u * 1024u * 1024u * 1024u; // unpacked, all together
    };

    // Unpacks all of it. "" or why it stopped; what was written until then stays.
    static std::string unpack(Stream& archive, Sink& to, const Limits& limits, const std::function<void()>& tick = {});
};

} // namespace updraft::legacy
