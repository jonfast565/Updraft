// +--------------------------------------------------------------------------------------------------+
// | File:        StateFile.h                                                                         |
// | Description: One file and its backup.                                                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/legacy/Export.h"
#include "updraft/legacy/Host.h"
#include "updraft/legacy/State.h"

#include <cstddef>
#include <functional>
#include <optional>
#include <string>
#include <string_view>

namespace updraft::legacy
{

// One file and its backup. The old systems cannot replace a file in one step, so the new state is written beside the
// old one, the old one is kept as the backup, and then the new one takes its name. A machine that stops at any point is
// left with at least one whole file.
class UPDRAFT_LEGACY_EXPORT StateFile
{
public:
    StateFile(Host& host, std::string folder);
    // A machine without any state file starts empty. One whose files are all damaged gets nullopt: starting empty would
    // accept an old policy again.
    std::optional<State> load(std::string* why) const;
    bool save(const State& state, std::string* why) const;
    bool isCurrent() const; // nobody else has written it since this one read or wrote it

private:
    std::string path(std::string_view name) const;

    static std::size_t mark(std::string_view bytes) { return std::hash<std::string_view>()(bytes); }

    Host& m_host;
    std::string m_folder;
    mutable std::size_t m_mark = 0; // of what it says now
};

} // namespace updraft::legacy
