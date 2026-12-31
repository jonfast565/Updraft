#include "FileChanges.h"

#include "../PackageFile.h"
#include "updraft/base/Text.h"
#include "updraft/legacy/SetupWork.h"

#include <algorithm>
#include <utility>

namespace updraft::legacy
{

using base::Json;
using base::Text;

FileChanges::FileChanges(Ground& ground, Journal& journal, const ScriptState& state, std::string work,
                         std::int64_t bytes)
    : m_ground(ground),
      m_journal(journal),
      m_state(state),
      m_work(std::move(work)),
      m_progress(ground.host, bytes, PackageFile::kUnpacked)
{}

// The folders on the way to this one that are not there yet, the outermost first.
std::vector<std::string> FileChanges::newFolders(const std::string& folder) const
{
    std::vector<std::string> out;

    for (std::string at = folder; !at.empty() && !m_ground.there(at); at = Ground::folderOf(at))
    {
        out.insert(out.begin(), at);
    }

    return out;
}

void FileChanges::takesAway(const std::string& path, Json::Array* undo, std::map<std::string, std::string>* backups)
{
    const std::string backup = m_journal.backup();

    undo->push_back(Journal::restoreFile(path, backup));
    (*backups)[path] = backup;
}

std::string FileChanges::put(const std::vector<Place>& files)
{
    Json::Array undo;
    std::map<std::string, std::string> backups;
    std::set<std::string> folders;

    if (const std::string problem = plan(files, &undo, &backups, &folders); !problem.empty())
    {
        return problem;
    }

    std::string why;
    if (!m_journal.record(std::move(undo), &why))
    {
        return why;
    }

    const std::string own = m_ground.script(m_ground.host.program());
    for (const Place& place : files)
    {
        if (const std::string problem = putOne(place, own, &backups); !problem.empty())
        {
            return problem;
        }
    }

    for (const std::string& folder : folders)
    {
        note("dir", folder);
    }

    return {};
}

void FileChanges::planFolders(const std::string& folder, Json::Array* undo, std::set<std::string>* folders) const
{
    for (const std::string& missing : newFolders(folder))
    {
        if (folders->insert(missing).second)
        {
            undo->push_back(Journal::removeFolder(missing));
        }
    }
}

// How each file and folder is undone, before anything is changed.
std::string FileChanges::plan(const std::vector<Place>& files, Json::Array* undo,
                              std::map<std::string, std::string>* backups, std::set<std::string>* folders)
{
    std::set<std::string> fresh;
    for (const Place& place : files)
    {
        planFolders(Ground::folderOf(place.to), undo, folders);

        if (isFolder(place.to))
        {
            return place.to + " is a folder";
        }

        if (fresh.count(place.to) || backups->count(place.to))
        {
            continue;
        }

        if (m_ground.there(place.to))
        {
            if (const std::string why = m_ground.computer.keeper(m_ground.native(place.to)); !why.empty())
            {
                return why;
            }

            takesAway(place.to, undo, backups);
        }
        else
        {
            undo->push_back(Journal::removeFile(place.to));
            fresh.insert(place.to);
        }
    }

    return {};
}

void FileChanges::tell(const Place& place, std::int64_t bytes) const
{
    SetupWork* work = m_ground.host.setupWork();
    if (work)
    {
        const double part = place.size > 0 ? double(std::min(bytes, place.size)) / double(place.size) : 1;

        work->file(m_ground.native(place.to), int(100 * part));
    }
}

void FileChanges::log(const char* what, const std::string& kind, const std::string& target,
                      const std::string& meta) const
{
    SetupWork* work = m_ground.host.setupWork();

    if (!work)
    {
        return;
    }

    const bool path = kind == "file" || kind == "dir" || kind == "link";

    work->note(std::string(what) + " " + (path ? m_ground.native(target) : target + (meta.empty() ? "" : "\\" + meta)));
}

// `own`: this client's program.
std::string FileChanges::putOne(const Place& place, const std::string& own, std::map<std::string, std::string>* backups)
{
    std::string sha;
    const std::int64_t before = m_progress.done();

    m_ground.copied = nullptr;

    if (place.payload)
    {
        m_ground.copied = [this, &place, before](std::int64_t bytes)
        {
            m_progress.add(bytes);
            tell(place, m_progress.done() - before);
        };
    }

    const bool ready =
        Text::equalsIgnoreCase(place.to, own) &&
        m_ground.copy(place.from, m_journal.fresh(), place.payload, &sha); // whole, before this client's own file goes

    if (!m_ground.makeFolder(Ground::folderOf(place.to)))
    {
        return "cannot create the folder " + Ground::folderOf(place.to);
    }

    if (const auto found = backups->find(place.to); found != backups->end())
    {
        if (!m_ground.move(place.to, found->second))
        {
            return place.to + " is in use: close it and try again";
        }

        backups->erase(found);
    }
    else if (m_ground.there(place.to) && !m_ground.remove(place.to))
    {
        return "cannot replace " + place.to;
    }

    if (!(ready && m_ground.move(m_journal.fresh(), place.to)) &&
        !m_ground.copy(place.from, place.to, place.payload, &sha))
    {
        return "cannot write " + place.to + " (is the disk full?)";
    }

    if (!sha.empty() && !place.sha256.empty() && sha != place.sha256)
    {
        return place.to + " was not written as it should be";
    }

    if (place.mode >= 0 && !m_ground.setMode(place.to, place.mode))
    {
        return "cannot change the permissions of " + place.to;
    }

    if (place.payload)
    {
        m_progress.reach(before + place.size); // the system may have copied it by itself
        tell(place, place.size);
    }

    note("file", place.to, place.payload ? (sha.empty() ? m_ground.sha256(place.to) : sha) : std::string());
    return {};
}

std::string FileChanges::folder(const std::string& path)
{
    if (m_ground.there(path) && !isFolder(path))
    {
        return path + " is a file";
    }

    Json::Array undo;
    const auto fresh = newFolders(path);

    for (const std::string& f : fresh)
    {
        undo.push_back(Journal::removeFolder(f));
    }

    std::string why;
    if (!m_journal.record(std::move(undo), &why))
    {
        return why;
    }

    if (!m_ground.makeFolder(path))
    {
        return "cannot create " + path;
    }

    for (const std::string& f : fresh)
    {
        note("dir", f);
    }

    if (Ground::inside(path, m_state.var("INSTDIR")))
    {
        note("dir", path);
    }

    return {};
}

std::string FileChanges::store(const std::string& path, const std::string& bytes)
{
    const std::string half = m_ground.script(m_work) + "/text";
    std::string why;

    if (!m_ground.write(half, bytes, &why))
    {
        return why;
    }

    const bool before = m_ground.there(path);

    const Installed file
    {
        "file",
        path,
        {}
    };

    const bool own = !before || m_installed.count(file); // else it was there before: not this package's to remove
    const int mode = before ? m_ground.computer.mode(m_ground.native(path)) : -1;

    why = put({ { half, path, mode, false, {} } });
    m_ground.remove(half);

    if (!own)
    {
        m_installed.erase(file);
    }

    return why;
}

std::optional<std::string> FileChanges::text(const std::string& path, std::string* why) const
{
    return m_ground.there(path) ? m_ground.read(path, why) : std::optional<std::string>(std::string());
}

bool FileChanges::remove(const std::vector<std::string>& paths, std::string* why)
{
    Json::Array undo;
    std::map<std::string, std::string> backups;

    for (const std::string& p : paths)
    {
        if (!m_ground.there(p) || isFolder(p))
        {
            continue;
        }

        if (*why = m_ground.computer.keeper(m_ground.native(p)); !why->empty())
        {
            return false;
        }

        takesAway(p, &undo, &backups);
    }

    if (!m_journal.record(std::move(undo), why))
    {
        return false;
    }

    int done = 0;
    for (const auto& [path, backup] : backups)
    {
        if (!m_ground.move(path, backup))
        {
            *why = path + " is in use: close it and try again";

            return false;
        }

        removed(path, ++done, int(backups.size()));
    }

    return true;
}

// The bars and the log of an uninstaller. An update takes files away, too: there the bars are the new ones'.
void FileChanges::removed(const std::string& path, int done, int all) const
{
    log("Removed", "file", path, {});

    SetupWork* work = m_ground.host.setupWork();
    if (work && m_goes)
    {
        work->file(m_ground.native(path), 100);
        work->progress(100 * done / all);
    }
}

bool FileChanges::removeFolders(const std::vector<std::string>& paths, std::string* why)
{
    std::vector<std::string> deepest = paths;

    const auto bySize = [](const std::string& a, const std::string& b)
    {
        return a.size() > b.size();
    };

    std::sort(deepest.begin(), deepest.end(), bySize);

    for (const std::string& p : deepest)
    {
        const auto names = isFolder(p) ? m_ground.list(p) : std::nullopt;
        if (!names || !names->empty())
        {
            continue;
        }

        if (!m_journal.record({ Journal::makeFolder(p) }, why))
        {
            return false;
        }

        m_ground.removeFolder(p);
        log("Removed", "dir", p, {});
    }

    return true;
}

std::string FileChanges::tree(const std::string& at, std::vector<std::string>* folders,
                              std::vector<std::string>* files) const
{
    const auto names = m_ground.list(at);

    if (!names)
    {
        return "cannot look into " + at;
    }

    for (const std::string& n : *names)
    {
        const std::string text = at + "/" + n;

        if (!isFolder(text))
        {
            files->push_back(text);
            continue;
        }

        folders->push_back(text);

        if (const std::string why = tree(text, folders, files); !why.empty())
        {
            return why;
        }
    }

    return {};
}

bool FileChanges::makeRoom(const std::string& path, std::string* why)
{
    base::Json::Array undo;
    std::map<std::string, std::string> backups;

    if (m_ground.there(path))
    {
        if (*why = m_ground.computer.keeper(m_ground.native(path)); !why->empty())
        {
            return false;
        }

        takesAway(path, &undo, &backups);
    }
    else
    {
        undo.push_back(Journal::removeFile(path));
    }

    if (!m_journal.record(std::move(undo), why))
    {
        return false;
    }

    if (!backups.empty() && !m_ground.move(path, backups.begin()->second))
    {
        *why = "cannot replace " + path;

        return false;
    }

    return true;
}

void FileChanges::renamed(const std::string& from, const std::string& to)
{
    std::set<Installed> now;

    for (Installed i : m_installed)
    {
        if (i.kind != "reg" && Ground::inside(i.target, from))
        {
            i.target = to + i.target.substr(from.size());
        }

        now.insert(std::move(i));
    }

    m_installed = std::move(now);
}

} // namespace updraft::legacy
