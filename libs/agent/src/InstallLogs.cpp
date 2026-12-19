#include "updraft/agent/InstallLogs.h"

#include "updraft/base/Fs.h"
#include "updraft/uds/Files.h"

#include <algorithm>
#include <filesystem>
#include <set>
#include <utility>

namespace updraft::agent {

InstallLog InstallLogs::read(const StateDb &db, const std::string &product, const std::string &version)
{
    InstallLog out;
    for (const InstallLogRow &r : db.installLog(product, version)) out.push_back({r.kind, r.target, r.meta, {}});
    return out;
}

bool InstallLogs::replace(StateDb &db, const std::string &product, const std::string &version, const InstallLog &log)
{
    std::vector<InstallLogRow> rows;
    for (const InstallLogEntry &e : log) rows.push_back({e.kind, e.target, e.meta});
    return db.replaceInstallLog(product, version, rows);
}

int InstallLogs::removeStale(const InstallLog &oldLog, const InstallLog &newLog)
{
    std::set<std::pair<std::string, std::string>> keep;
    for (const InstallLogEntry &e : newLog) keep.insert({e.kind, e.target});
    std::vector<std::string> dirs;
    int removed = 0;
    for (const InstallLogEntry &e : oldLog) {
        if (keep.contains({e.kind, e.target})) continue;
        if (e.kind == "file" || e.kind == "symlink" || e.kind == "pending_delete") { if (uds::Files::removeFileOrLink(e.target)) ++removed; }
        else if (e.kind == "dir") dirs.push_back(e.target);
    }
    std::sort(dirs.begin(), dirs.end(), [](const std::string &a, const std::string &b) { return a.size() > b.size(); });
    for (const std::string &d : dirs) {   // only empty folders go
        std::error_code ec;
        if (std::filesystem::is_directory(std::filesystem::symlink_status(base::Fs::path(d), ec))) std::filesystem::remove(base::Fs::path(d), ec);
    }
    return removed;
}

} // namespace updraft::agent
