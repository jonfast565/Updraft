#include "updraft/agent_install/InstallLogs.h"

#include "updraft/base/Fs.h"
#include "updraft/uds/Files.h"
#include "updraft/uds/PackagedFiles.h"

#include <algorithm>
#include <filesystem>
#include <set>
#include <utility>

namespace updraft::agent
{

InstallLog InstallLogs::read(const StateDb& db, const std::string& product, const std::string& version)
{
    InstallLog out;

    for (const InstallLogRow& r : db.installLog(product, version))
    {
        out.push_back({ r.kind, r.target, r.meta, {} });
    }

    return out;
}

bool InstallLogs::replace(StateDb& db, const std::string& product, const std::string& version, const InstallLog& log)
{
    std::vector<InstallLogRow> rows;

    for (const InstallLogEntry& e : log)
    {
        rows.push_back({ e.kind, e.target, e.meta });
    }

    return db.replaceInstallLog(product, version, rows);
}

InstallLog InstallLogs::withEarlier(const InstallLog& oldLog, const InstallLog& newLog)
{
    std::set<std::pair<std::string, std::string>> logged;

    for (const InstallLogEntry& e : newLog)
    {
        logged.insert({ e.kind, e.target });
    }

    const auto onDisk = [](const InstallLogEntry& e)
    {
        return e.kind == "file" || e.kind == "symlink" || e.kind == "dir" || e.kind == "pending_delete";
    };

    InstallLog out;

    for (const InstallLogEntry& e : oldLog)
    {
        if (!logged.contains({ e.kind, e.target }) && (!onDisk(e) || base::Fs::existsAny(e.target)))
        {
            out.push_back(e);
        }
    }

    out.insert(out.end(), newLog.begin(), newLog.end());
    return out;
}

int InstallLogs::removeStale(const InstallLog& oldLog, const InstallLog& newLog)
{
    std::set<std::pair<std::string, std::string>> keep;

    for (const InstallLogEntry& entry : newLog)
    {
        keep.insert({ entry.kind, entry.target });
    }

    uds::PackagedFiles packaged = uds::PackagedFiles::ofThisSystem();

    // one that a system package brought since then isn't this product's any more
    const auto isOurs = [&](const std::string& path)
    {
        return packaged.refusal(path, uds::PackagedFiles::Change::Remove).empty();
    };

    std::vector<std::string> dirs;
    int removed = 0;

    for (const InstallLogEntry& entry : oldLog)
    {
        if (keep.contains({ entry.kind, entry.target }))
        {
            continue;
        }

        const bool isFile = entry.kind == "file" || entry.kind == "symlink" || entry.kind == "pending_delete";
        if (isFile && isOurs(entry.target) && uds::Files::removeFileOrLink(entry.target))
        {
            ++removed;
        }
        else if (entry.kind == "dir")
        {
            dirs.push_back(entry.target);
        }
    }

    const auto bySize = [](const std::string& a, const std::string& b)
    {
        return a.size() > b.size();
    };

    std::ranges::sort(dirs, bySize);

    for (const std::string& dir : dirs)
    {
        // only empty folders go
        std::error_code ec;
        if (std::filesystem::is_directory(std::filesystem::symlink_status(base::Fs::path(dir), ec)))
        {
            std::filesystem::remove(base::Fs::path(dir), ec);
        }
    }

    return removed;
}

} // namespace updraft::agent
