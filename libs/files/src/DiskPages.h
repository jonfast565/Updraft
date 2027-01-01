// +--------------------------------------------------------------------------------------------------+
// | File:        DiskPages.h                                                                         |
// | Description: The folders somebody looks at, read once and put in order here, so that any part of |
// |              them can be shown at once.                                                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "NameSearch.h"
#include "Ranked.h"

#include "updraft/files/Disk.h"
#include "updraft/files/Look.h"
#include "updraft/files/Messages.h"
#include "updraft/files/Reach.h"

#include <array>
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
// what the searches have found so far: one for everything, one for folders only.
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

    // `goesOn` is called now and then while a step takes long. False: nobody waits for this search any more.
    void find(const NameSearch::What& what, std::function<bool()> goesOn);

    void stop(bool folders) { m_hunts[folders].search.reset(); } // what was found stays; never within its step()

    bool searching(bool folders) const { return m_hunts[folders].search != nullptr; }

    bool stepping(bool folders) const { return m_hunts[folders].stepping; }

    bool step(bool folders); // false: the search is over

    const std::string& code(bool folders) const { return m_hunts[folders].code; }

    std::uint64_t looked(bool folders) const { return m_hunts[folders].looked; }

    std::size_t found(bool folders) const { return m_hunts[folders].results.all.size(); }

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

    struct Hunt
    {
        Folder results;
        std::unique_ptr<NameSearch> search;
        std::uint64_t looked = 0;
        std::string code;
        bool stepping = false;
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
    std::array<Hunt, 2> m_hunts;                   // for everything, for folders
};

} // namespace updraft::files
