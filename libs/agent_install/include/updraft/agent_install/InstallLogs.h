// +--------------------------------------------------------------------------------------------------+
// | File:        InstallLogs.h                                                                       |
// | Description: What each installed version put on disk, as the state database keeps it (kind,      |
// |              target and meta; not the section).                                                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent_install/Export.h"
#include "updraft/state/StateDb.h"
#include "updraft/uds/InstallLogEntry.h"

#include <string>

namespace updraft::agent
{

// What each installed version put on disk, as the state database keeps it (kind, target and meta; not the section).
class UPDRAFT_AGENT_INSTALL_EXPORT InstallLogs
{
public:
    static InstallLog read(const StateDb& db, const std::string& product, const std::string& version);
    static bool replace(StateDb& db, const std::string& product, const std::string& version, const InstallLog& log);
    // The new version's log, and before it what the old one logged and is still there: an installer logs only what it
    // makes, and an update finds its folders in place.
    static InstallLog withEarlier(const InstallLog& oldLog, const InstallLog& newLog);
    // Removes the files, links and (empty) folders the old version installed and the new one does not; the number of
    // files and links removed.
    static int removeStale(const InstallLog& oldLog, const InstallLog& newLog);
};

} // namespace updraft::agent
