#include "NameSearch.h"

#include "updraft/files/Names.h"

namespace updraft::files
{

NameSearch::NameSearch(const Disk& disk, const Reach& reach, const std::string& folder, const std::string& text,
                       std::function<bool()> meanwhile)
    : m_disk(disk),
      m_reach(reach),
      m_meanwhile(std::move(meanwhile)),
      m_folder(folder),
      m_text(Names::folded(text))
{}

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
    const std::string path = folder.empty() ? m_folder : Names::join(m_folder, folder);
    std::vector<Entry> entries;

    // of a very large folder only what counts is kept
    const auto counts = [this](const Entry& e)
    {
        if (++m_looked % 1000 == 0 && !m_meanwhile())
        {
            return Disk::Take::Stop;
        }

        const bool wanted =
            e.usable && (e.kind == Entry::Kind::Folder || Names::folded(e.name).find(m_text) != std::string::npos);

        return wanted ? Disk::Take::Keep : Disk::Take::Skip;
    };

    std::string why = m_reach.refusal(path, Reach::Use::Look);

    why = why.empty() ? m_disk.list(path, &entries, counts) : why;

    if (!why.empty() && folder.empty())
    {
        m_code = why;

        return false;
    }

    for (Entry& e : entries)
    {
        const std::string name = folder.empty() ? e.name : folder + "/" + e.name;

        if (m_reach.isOwn(e) || m_folder.size() + name.size() >= Names::kPath)
        {
            continue;
        }

        if (e.kind == Entry::Kind::Folder && m_disk.searched(Names::join(m_folder, name)))
        {
            m_below.push_back(name);
        }

        if (Names::folded(e.name).find(m_text) != std::string::npos)
        {
            e.name = name;
            m_found.push_back(std::move(e));
        }
    }

    m_code = m_looked >= kLooked ? "more" : "";

    return m_code.empty();
}

} // namespace updraft::files
