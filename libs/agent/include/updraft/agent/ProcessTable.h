#pragma once
#include "updraft/agent/Export.h"
#include "updraft/manage/Items.h"

#include <map>
#include <optional>
#include <string>
#include <vector>

namespace updraft::agent {

// The processes of this machine, and ending one. A process is its number and when it started: numbers are used again.
class UPDRAFT_AGENT_EXPORT ProcessTable {
public:
    static std::vector<manage::Process> list();
    // "" when it is gone, busy when it was told and is still there, else gone, permission, own-process, system-process or failed.
    static std::string end(std::uint64_t pid, std::uint64_t started, bool force);

    // Linux: <root>/proc, so a made-up one is read everywhere.
    static std::vector<manage::Process> fromProc(const std::string &root, std::uint64_t ticks, std::uint64_t page, std::uint64_t self);
    static std::optional<manage::Process> fromStat(const std::string &stat, std::uint64_t ticks, std::uint64_t page);
    static std::string commandLine(const std::string &nulSeparated);

private:
    static std::optional<manage::Process> one(std::uint64_t pid);   // as it is now
    static std::string tell(const manage::Process &p, bool force);
    static std::string user(std::uint32_t uid);
    static void protect(manage::Process *p, std::uint64_t self);
};

} // namespace updraft::agent
