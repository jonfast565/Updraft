#include "updraft/files/Reach.h"

#include "updraft/files/Names.h"

#include <algorithm>

namespace updraft::files
{

using Ids = std::vector<Entry::Id>;

namespace
{

Ids idsOf(const Disk& disk, const std::vector<std::string>& paths)
{
    Ids ids;

    for (const std::string& path : paths)
    {
        Entry e;

        // a link there is taken for what it leads to
        const Ids way = disk.look(path, &e).empty() ? disk.way(path) : Ids();
        if (!way.empty() && way.back().known())
        {
            ids.push_back(way.back());
        }
    }

    return ids;
}

bool has(const Ids& ids, const Entry::Id& id)
{
    return id.known() && std::ranges::find(ids, id) != ids.end();
}

} // namespace

Reach::Reach(const Disk& disk, std::vector<std::string> folders, std::vector<std::string> never)
    : m_disk(disk),
      m_folders(std::move(folders)),
      m_never(std::move(never)),
      m_folderIds(idsOf(disk, m_folders)),
      m_neverIds(idsOf(disk, m_never))
{}

// Made when the operation begins: the folder may have been taken away and made again since the last one.
std::shared_ptr<const Reach> Reach::of(const Operation& op, const Disk& disk, const std::vector<std::string>& never,
                                       std::shared_ptr<const Reach> all)
{
    return op.within.empty() ? std::move(all)
                             : std::make_shared<const Reach>(disk, std::vector<std::string>{ op.within }, never);
}

bool Reach::isOwn(const Entry& e) const
{
    return has(m_neverIds, e.id);
}

bool Reach::listed(const std::string& path, const Ids& way) const
{
    const auto inIt = [&](const std::string& folder)
    {
        return Names::holds(folder, path) && (m_disk.sameLetters() || path.starts_with(folder));
    };

    const auto known = [&](const Entry::Id& id)
    {
        return has(m_folderIds, id);
    };

    // by what it is, where the system can tell, so that no other name for it counts
    return m_folderIds.empty() ? std::ranges::any_of(m_folders, inIt) : std::ranges::any_of(way, known);
}

// Whether a link stands between a listed folder and this. Where it leads may be outside of the folder, and not every
// system's disk refuses to go through one.
bool Reach::leadsOut(const std::string& path, bool enters) const
{
    const auto same = [](const std::string& folder, const std::string& at)
    {
        return Names::holds(folder, at) && Names::holds(at, folder);
    };

    for (std::string at = path; !at.empty(); at = Names::folderOf(at))
    {
        Entry e;
        const bool there = m_disk.look(at, &e).empty();

        const auto matches = [&](const std::string& folder)
        {
            return same(folder, at);
        };

        const bool listedOne = std::ranges::any_of(m_folders, matches);
        if (listedOne || (there && has(m_folderIds, e.id)))
        {
            return false;
        }

        if (there && e.kind == Entry::Kind::Link && (enters || at != path))
        {
            return true;
        }
    }

    return false;
}

bool Reach::own(const std::string& path, const Ids& way) const
{
    const auto inIt = [&](const std::string& never)
    {
        return Names::holds(never, path);
    };

    const auto known = [&](const Entry::Id& id)
    {
        return has(m_neverIds, id);
    };

    return std::ranges::any_of(m_never, inIt) || std::ranges::any_of(way, known);
}

bool Reach::aboveOwn(const std::string& path) const
{
    Entry e;

    m_disk.look(path, &e);

    const auto isAbove = [&](const std::string& never)
    {
        return Names::holds(path, never) || has(m_disk.way(never), e.id);
    };

    return std::ranges::any_of(m_never, isAbove);
}

std::string Reach::stands(const std::string& path) const
{
    const auto isFixed = [&](const std::string& fixed)
    {
        return Names::holds(path, fixed);
    };

    if (std::ranges::any_of(m_disk.fixed(), isFixed))
    {
        return "system-folder";
    }

    Entry itself;
    Entry above;
    const std::string folder = Names::folderOf(path);

    if (folder.empty())
    {
        return "volume";
    }

    const bool seen = m_disk.look(path, &itself).empty() && m_disk.look(folder, &above).empty();
    const bool mounted = seen && itself.kind == Entry::Kind::Folder && itself.id.volume != above.id.volume;

    return mounted ? "volume" : "";
}

std::string Reach::refusal(const std::string& path, Use use) const
{
    if (!Names::absolute(path))
    {
        return "path";
    }

    const Ids way = m_disk.way(path);

    if (own(path, way))
    {
        return "own";
    }

    if (!m_folders.empty() && !listed(path, way))
    {
        return "not-listed";
    }

    if (!m_folders.empty() && leadsOut(path, use == Use::Enter))
    {
        return "link";
    }

    if (use != Use::Uproot)
    {
        return {};
    }

    return aboveOwn(path) ? "own" : stands(path);
}

std::vector<Entry> Reach::roots() const
{
    if (m_folders.empty())
    {
        return m_disk.roots();
    }

    std::vector<Entry> out;

    for (const std::string& folder : m_folders)
    {
        Entry e;
        e.name = folder;
        e.kind = Entry::Kind::Folder;

        out.push_back(e);
    }

    return out;
}

} // namespace updraft::files
