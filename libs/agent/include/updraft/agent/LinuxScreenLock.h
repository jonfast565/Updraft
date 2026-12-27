// +--------------------------------------------------------------------------------------------------+
// | File:        LinuxScreenLock.h                                                                   |
// | Description: GNOME and KDE, whichever is installed; both when both are.                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/Export.h"
#include "updraft/agent/IniText.h"
#include "updraft/agent/LinuxFiles.h"

#include <string>
#include <vector>

namespace updraft::agent
{

// GNOME and KDE, whichever is installed; both when both are.
class UPDRAFT_AGENT_EXPORT LinuxScreenLock : public LinuxFiles
{
public:
    using LinuxFiles::LinuxFiles;
    Seen look(const SystemItem& item) override;
    Done apply(const SystemItem& item, const base::Json& now) override;

private:
    bool gnome() const { return m_host.has("/usr/bin/gnome-shell") && m_host.has("/usr/bin/dconf"); }

    bool kde() const { return m_host.has("/usr/bin/plasmashell"); }

    bool gnomeLocks(int seconds) const;
    IniText::Groups gnomeValues(std::string* why) const;
    static void put(const IniText::Groups& values, IniText::Groups* all); // over those that are there
    int gnomeSeconds(int minutes) const;
    int kdeMinutes(int minutes) const;
    bool kdeLocks(int minutes) const;
    std::vector<std::string> files() const;
    std::string settled() const override;
};

} // namespace updraft::agent
