#include "TreeWalk.h"

#include "updraft/files/Names.h"

#include <algorithm>

namespace updraft::files
{

TreeWalk::TreeWalk(const Disk& disk, const Reach& reach, const std::vector<std::string>& paths, Reach::Use use,
                   std::size_t most)
    : m_disk(disk),
      m_reach(reach),
      m_use(use),
      m_most(most),
      m_paths(paths)
{}

bool TreeWalk::refuse(const std::string& code, const std::string& path)
{
    m_code = code;
    m_detail = path;
    return false;
}

bool TreeWalk::take(const Entry& e, const std::string& path, const std::string& item, std::uint64_t volume)
{
    if (m_reach.isOwn(e))
    {
        return refuse("own", path);
    }

    if (!e.usable || path.size() > Names::kPath)
    {
        return refuse("name", path);
    }

    if (m_found.size() >= m_most)
    {
        return refuse("too-many", path);
    }

    const bool folder = e.kind == Entry::Kind::Folder;

    if (folder && e.id.volume != volume)
    {
        return refuse("volume", path);
    }

    Found found;
    found.item = { item, folder, e.kind == Entry::Kind::File ? e.size : 0, e.changed };
    found.path = path;
    found.kind = e.kind;

    m_bytes += found.item.size;
    m_found.push_back(std::move(found));

    if (folder)
    {
        m_open.push_back({ path, item, volume });
    }

    return true;
}

bool TreeWalk::step()
{
    if (!m_open.empty())
    {
        const Open folder = m_open.back();
        std::vector<Entry> entries;

        m_open.pop_back();

        if (const std::string why = m_disk.list(folder.path, &entries); !why.empty())
        {
            return refuse(why, folder.path);
        }

        const auto take = [&](const Entry& e)
        {
            return this->take(e, Names::join(folder.path, e.name), folder.item + "/" + e.name, folder.volume);
        };

        return std::ranges::all_of(entries, take);
    }

    if (m_next == m_paths.size())
    {
        return false;
    }

    const std::string& path = m_paths[m_next++];
    Entry e;

    if (const std::string why = m_reach.refusal(path, m_use); !why.empty())
    {
        return refuse(why, path);
    }

    if (const std::string why = m_disk.look(path, &e); !why.empty())
    {
        return refuse(why, path);
    }

    return take(e, path, Names::last(path), e.id.volume);
}

} // namespace updraft::files
