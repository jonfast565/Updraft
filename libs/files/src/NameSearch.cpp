#include "NameSearch.h"

#include "updraft/files/Names.h"

namespace updraft::files
{

NameSearch::NameSearch(const Disk& disk, const Reach& reach, const What& what, std::function<bool()> meanwhile)
    : m_disk(disk),
      m_reach(reach),
      m_meanwhile(std::move(meanwhile)),
      m_folder(what.folder),
      m_text(Names::folded(what.text)),
      m_folders(what.folders)
{
    if (!m_folder.empty())
    {
        m_level.emplace_back();
        return;
    }

    for (const Entry& root : reach.roots())
    {
        if (m_roots.insert(root.name).second)
        {
            m_level.push_back(root.name);
        }
    }
}

std::string NameSearch::pathOf(const std::string& name) const
{
    return m_folder.empty() ? name : name.empty() ? m_folder : Names::join(m_folder, name);
}

bool NameSearch::fits(const Entry& e) const
{
    return (!m_folders || e.kind == Entry::Kind::Folder) && Names::folded(e.name).find(m_text) != std::string::npos;
}

bool NameSearch::step()
{
    if (m_next == m_level.size())
    {
        m_level = std::exchange(m_below, {});
        m_next = 0;
    }

    if (m_level.empty())
    {
        return false;
    }

    const std::string folder = std::move(m_level[m_next++]);
    const std::string path = pathOf(folder);
    std::vector<Entry> entries;

    // of a very large folder only what counts is kept
    const auto counts = [this](const Entry& e)
    {
        if (++m_looked % 1000 == 0 && !m_meanwhile())
        {
            m_over = true;

            return Disk::Take::Stop;
        }

        return e.usable && (e.kind == Entry::Kind::Folder || fits(e)) ? Disk::Take::Keep : Disk::Take::Skip;
    };

    std::string why = m_reach.refusal(path, Reach::Use::Look);

    why = why.empty() ? m_disk.list(path, &entries, counts) : why;

    if (m_over || (!why.empty() && folder.empty()))
    {
        m_code = m_over ? "over" : why;

        return false;
    }

    for (Entry& e : entries)
    {
        const std::string name = folder.empty() ? e.name : Names::join(folder, e.name);

        if (m_reach.isOwn(e) || m_folder.size() + name.size() >= Names::kPath)
        {
            continue;
        }

        const std::string whole = pathOf(name);
        if (e.kind == Entry::Kind::Folder && !m_roots.contains(whole) && m_disk.searched(whole))
        {
            m_below.push_back(name);
        }

        if (fits(e))
        {
            e.name = name;
            m_found.push_back(std::move(e));
        }
    }

    m_code = m_looked >= kLooked ? "more" : "";

    return m_code.empty();
}

} // namespace updraft::files
