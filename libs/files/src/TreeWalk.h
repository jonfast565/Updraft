// +--------------------------------------------------------------------------------------------------+
// | File:        TreeWalk.h                                                                          |
// | Description: Everything an operation is about: the named files, and folders with all that is in  |
// |              them, a folder before what is in it.                                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/files/Disk.h"
#include "updraft/files/Item.h"
#include "updraft/files/Reach.h"

#include <cstdint>
#include <string>
#include <vector>

namespace updraft::files
{

// Everything an operation is about: the named files, and folders with all that is in them, a folder before what is in
// it. It goes folder by folder, follows no link and stays on the volume it began on.
class TreeWalk
{
public:
    struct Found
    {
        Item item;
        std::string path;
        Entry::Kind kind = Entry::Kind::File;
    };

    TreeWalk(const Disk& disk, const Reach& reach, const std::vector<std::string>& paths, Reach::Use use,
             std::size_t most);

    bool step(); // false: that was all, or it can't be done

    const std::string& code() const { return m_code; } // "" = it can

    const std::string& detail() const { return m_detail; }

    std::vector<Found>& found() { return m_found; }

    std::uint64_t bytes() const { return m_bytes; }

private:
    struct Open
    {
        std::string path;
        std::string item;
        std::uint64_t volume = 0;
    };

    bool refuse(const std::string& code, const std::string& path);
    bool take(const Entry& e, const std::string& path, const std::string& item, std::uint64_t volume);

    const Disk& m_disk;
    const Reach& m_reach;
    Reach::Use m_use;
    std::size_t m_most;
    std::vector<std::string> m_paths;
    std::size_t m_next = 0;
    std::vector<Open> m_open; // folders still to be looked into
    std::vector<Found> m_found;
    std::uint64_t m_bytes = 0;
    std::string m_code;
    std::string m_detail;
};

} // namespace updraft::files
