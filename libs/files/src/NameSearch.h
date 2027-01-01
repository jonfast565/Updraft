// +--------------------------------------------------------------------------------------------------+
// | File:        NameSearch.h                                                                        |
// | Description: Looks for names in a folder and everything below it, one folder at a time, the      |
// |              nearer ones first.                                                                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/files/Disk.h"
#include "updraft/files/Reach.h"

#include <cstdint>
#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace updraft::files
{

// Looks for names in a folder and everything below it, one folder at a time, the nearer ones first. It follows no link.
// What can't be looked into is passed over: somebody searches a whole disk, and some of it is always closed.
class NameSearch
{
public:
    static constexpr std::uint64_t kLooked = 20'000'000;

    NameSearch(const Disk& disk, const Reach& reach, const std::string& folder, const std::string& text,
               std::function<bool()> meanwhile);

    bool step(); // false: that was all

    const std::string& code() const { return m_code; } // "" = all was looked through, or why not

    std::vector<Entry> take() { return std::exchange(m_found, {}); } // since the last time; names from the folder on

    std::uint64_t looked() const { return m_looked; }

private:
    const Disk& m_disk;
    const Reach& m_reach;
    std::function<bool()> m_meanwhile; // is called now and then; false: nobody waits any more
    std::string m_folder;
    std::string m_text;
    std::vector<std::string> m_level{ std::string() }; // folders to look into, from the one it began in
    std::vector<std::string> m_below;
    std::size_t m_next = 0;
    std::vector<Entry> m_found;
    std::uint64_t m_looked = 0;
    std::string m_code;
};

} // namespace updraft::files
