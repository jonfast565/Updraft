// +--------------------------------------------------------------------------------------------------+
// | File:        FileRows.h                                                                          |
// | Description: What the fleet's people do with this computer's files, as the windows list it: what |
// |              is looked for, which one is chosen, and which were asked to stop.                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/legacy/Export.h"
#include "updraft/legacy/FileLine.h"

#include <cstdint>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::legacy
{

// What the fleet's people do with this computer's files, as the windows list it: what is looked for, which one is
// chosen, and which were asked to stop.
class UPDRAFT_LEGACY_EXPORT FileRows
{
public:
    bool read(std::string_view file); // files.ini; true when something is new

    void seek(const std::string& text);

    const std::string& sought() const { return m_sought; }

    std::vector<const FileLine*> shown() const;
    int row() const; // of the chosen one, -1 without
    void choose(int row);
    const FileLine* chosen() const;

    bool canStop() const;
    FileLine::Wished stop(); // the chosen one: what to tell the client that works (FileLine::ask)

    std::string state(const FileLine& line) const;

    bool any() const { return !m_all.empty(); }

    bool works() const; // on one of them, or somebody is connected

private:
    std::string m_file;
    std::vector<FileLine> m_all;
    std::set<std::uint64_t> m_stopped; // asked, and not over yet
    std::string m_sought;
    std::uint64_t m_chosen = 0;
    bool m_has = false; // one is chosen: a session has the number 0
};

} // namespace updraft::legacy
