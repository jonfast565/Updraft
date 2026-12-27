// +--------------------------------------------------------------------------------------------------+
// | File:        ProcessTable.h                                                                      |
// | Description: The processes of this machine, and ending one.                                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/manage/Export.h"
#include "updraft/manage/Process.h"

#include <map>
#include <optional>
#include <string>
#include <vector>

namespace updraft::manage
{

// The processes of this machine, and ending one. A process is its number and when it started: numbers are used again.
class UPDRAFT_MANAGE_EXPORT ProcessTable
{
public:
    static std::vector<Process> list();
    // "" when it is gone, busy when it was told and is still there, else gone, permission, own-process, system-process
    // or failed.
    static std::string end(std::uint64_t pid, std::uint64_t started, bool force);

    // Of whoever runs this program, and only theirs, whatever else it may see; none for root, who has the whole system.
    // What their session stands on, and Updraft, is `fixed`.
    static std::vector<Process> own();
    static std::vector<Process> ownOf(std::vector<Process> all, std::uint64_t self);
    static bool forPerson(); // whoever runs this program is a person with programs of their own
    // One of own(), or "gone". Not forced: it is asked, and may ask back what to save ("busy").
    static std::string endOwn(std::uint64_t pid, std::uint64_t started, bool force);

    // Linux: <root>/proc, so a made-up one is read everywhere.
    static std::vector<Process> fromProc(const std::string& root, std::uint64_t ticks, std::uint64_t page,
                                         std::uint64_t self);
    static std::optional<Process> fromStat(const std::string& stat, std::uint64_t ticks, std::uint64_t page);
    static std::string commandLine(const std::string& nulSeparated);

private:
    static std::optional<Process> one(std::uint64_t pid); // as it is now
    static std::string ask(const Process& p); // as its own close button would: "", busy; "force" where only end() can
    static std::string tell(const Process& p, bool force);
    static std::string user(std::uint32_t uid);
    static void protect(Process* p, std::uint64_t self);
};

} // namespace updraft::manage
