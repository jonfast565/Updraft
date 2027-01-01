// +--------------------------------------------------------------------------------------------------+
// | File:        DiskPages.h                                                                         |
// | Description: The folders somebody looks at, read once and put in order here, so that any part of |
// |              them can be shown at once.                                                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "NameSearch.h"
#include "Ranked.h"

#include "updraft/files/Disk.h"
#include "updraft/files/Look.h"
#include "updraft/files/Messages.h"
#include "updraft/files/Reach.h"

#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace updraft::files
{

// The folders somebody looks at, read once and put in order here, so that any part of them can be shown at once. Also
// what a search has found so far.
class DiskPages
{
public:
    // While something large is read, `meanwhile` is called now and then, and may ask for other pages here: whoever
    // went on to another folder doesn't wait for it. False: nobody waits any more.
    DiskPages(const Disk& disk, const Reach& reach, std::function<bool()> meanwhile)
        : m_disk(disk),
          m_reach(reach),
          m_meanwhile(std::move(meanwhile))
    {}

    bool isReading(const std::string& folder) const { return m_reading.contains(folder); }

    std::string page(const Messages::Page& q, Messages::Paged* out); // "" or why not

    void find(const std::string& folder, const std::string& text);

    void stop() { m_search.reset(); } // what was found stays

    bool searching() const { return m_search != nullptr; }

    bool step(); // false: the search is over

    const std::string& code() const { return m_code; }

    std::uint64_t looked() const { return m_looked; }

    std::size_t found() const { return m_results.all.size(); }

private:
    static constexpr std::size_t kFolders = 8;
    static constexpr std::size_t kOrders = 3;     // of one folder: in the list, in the tree
    static constexpr std::size_t kKept = 200'000; // names of the folders but the last
    static constexpr std::size_t kFound = 1'000'000;

    struct Ordered
    {
        Look look;
        std::size_t of = 0; // how many there were
        std::vector<std::uint32_t> rows;
    };

    struct Folder
    {
        std::string path;
        std::vector<Entry> all;
        std::deque<Ordered> orders;
    };

    static bool isBefore(const Ranked& a, const Ranked& b, const Look& look);
    static Ranked ranked(const Entry& e, std::uint32_t at, Look::Order order);

    std::string read(const std::string& path, bool fresh, Folder** out);
    void forget();
    static const Ordered& ordered(Folder& folder, const Look& look);

    const Disk& m_disk;
    const Reach& m_reach;
    std::function<bool()> m_meanwhile;
    std::set<std::string> m_reading;
    std::deque<std::unique_ptr<Folder>> m_folders; // the last one that was asked for first
    Folder m_results;
    std::unique_ptr<NameSearch> m_search;
    std::uint64_t m_looked = 0;
    std::string m_code;
};

} // namespace updraft::files
