// +--------------------------------------------------------------------------------------------------+
// | File:        SystemHost.h                                                                        |
// | Description: Programs and settings files of a Mac or of Linux.                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/machine_facts/Export.h"
#include "updraft/machine_facts/PostureCollector.h"
#include "updraft/machine_facts/SystemRecordFile.h"

#include <optional>
#include <string>
#include <vector>

// What the parts of SystemKeeper reach a system through. Tests give their own, so every system's part is tried on every
// system.

namespace updraft::agent
{

// Programs and settings files of a Mac or of Linux.
class UPDRAFT_MACHINE_FACTS_EXPORT SystemHost
{
public:
    using Args = std::vector<std::string>;

    SystemHost(PostureCollector::Exec exec, std::string root = {})
        : m_exec(std::move(exec)),
          m_root(std::move(root))
    {}

    const PostureCollector::Exec& exec() const { return m_exec; }

    const std::string& root() const { return m_root; }

    bool has(const std::string& path) const;
    std::optional<std::string> ask(const std::string& program,
                                   const Args& args) const;               // what it printed; nothing when it failed
    std::string tell(const std::string& program, const Args& args) const; // "" or why it failed
    // A small settings file. Null: there is none. `why`: there is one that can't be read.
    base::Json text(const std::string& path, std::string* why) const;
    std::string write(const std::string& path, const base::Json& text) const; // null removes it
    std::vector<std::string>
    list(const std::string& folder) const; // its files by name, in order; none where there is no folder

    bool unitOn(const std::string& unit) const;                  // it starts with the system
    std::string setUnit(const std::string& unit, bool on) const; // now, too

private:
    PostureCollector::Exec m_exec;
    std::string m_root;
};

} // namespace updraft::agent
