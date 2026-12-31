// +--------------------------------------------------------------------------------------------------+
// | File:        InstallQueue.h                                                                      |
// | Description: The jobs that wait for the one that runs, in the order they came.                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent_install/Export.h"
#include "updraft/agent_install/InstallSpec.h"

#include <deque>
#include <functional>
#include <optional>
#include <string>

namespace updraft::agent
{

// The jobs that wait for the one that runs, in the order they came. One that somebody holds keeps its place.
class UPDRAFT_AGENT_INSTALL_EXPORT InstallQueue
{
public:
    using Which = std::function<bool(const InstallSpec& spec)>;

    void add(const InstallSpec& spec) { m_waiting.push_back(spec); }

    bool any(const Which& which) const;
    void drop(const Which& which);
    InstallSpec* find(const std::string& logId); // null when none waits under that id
    int ready() const;                           // those that nobody holds
    std::optional<InstallSpec> takeFirst();      // of those

    bool empty() const { return m_waiting.empty(); }

    const std::deque<InstallSpec>& all() const { return m_waiting; }

private:
    std::deque<InstallSpec> m_waiting;
};

} // namespace updraft::agent
