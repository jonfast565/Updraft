// +--------------------------------------------------------------------------------------------------+
// | File:        LinuxFiles.h                                                                        |
// | Description: Settings files and timers of Linux.                                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/machine_facts/Export.h"
#include "updraft/machine_facts/SystemHost.h"

#include <map>
#include <string>
#include <vector>

// What is a value in a settings file, in the registry or in a Mac's preferences, for SystemKeeper: the screen lock,
// automatic updates, and single values the fleet names itself.

namespace updraft::agent
{

// Settings files and timers of Linux. `now`: {"files": {path: its text or null}, "units": {name: whether it is on}}
class UPDRAFT_MACHINE_FACTS_EXPORT LinuxFiles : public SystemPart
{
public:
    explicit LinuxFiles(SystemHost host)
        : m_host(std::move(host))
    {}

    Done restore(const SystemItem& item, const base::Json& before) override;

protected:
    base::Json read(const std::vector<std::string>& files, const std::vector<std::string>& units,
                    std::string* why) const;
    Done write(const std::map<std::string, std::string>& files, const std::vector<std::string>& units) const;

    virtual std::string settled() const
    {
        return {};
    } // after files were changed: "" or why the system doesn't take them

    SystemHost m_host;
};

} // namespace updraft::agent
