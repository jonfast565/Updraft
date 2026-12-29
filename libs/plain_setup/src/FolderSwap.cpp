#include "updraft/plain_setup/FolderSwap.h"

#include "updraft/plain_setup/SetupList.h"

namespace updraft::plain_setup
{

using Kind = SetupDisk::Kind;

FolderSwap::FolderSwap(SetupDisk& disk, std::string folder)
    : m_disk(disk),
      m_folder(std::move(folder))
{}

std::string FolderSwap::parentOf(const std::string& path)
{
    const auto slash = path.rfind('/');

    return slash == std::string::npos ? std::string() : path.substr(0, slash);
}

std::string FolderSwap::work(const std::string& path) const
{
    return m_disk.join(m_folder, std::string(SetupList::kWork) + (path.empty() ? "" : "/" + path));
}

std::string FolderSwap::bringBack(const std::string& path)
{
    const std::string from = path.empty() ? work("old") : work("old/" + path);

    if (m_disk.kind(from) == Kind::Folder)
    {
        for (const std::string& name : m_disk.names(from))
        {
            if (std::string why = bringBack(path.empty() ? name : path + "/" + name); !why.empty())
            {
                return why;
            }
        }

        m_disk.removeFolder(from);
        return {};
    }

    const std::string to = m_disk.join(m_folder, path);

    if (m_disk.kind(to) == Kind::File)
    {
        m_disk.removeFile(to);
    }

    return m_disk.makeFolders(m_folder, parentOf(path), nullptr) && m_disk.move(from, to)
               ? ""
               : "Can't bring back " + to + ". Close the application first.";
}

std::string FolderSwap::recover()
{
    if (m_disk.kind(work("")) == Kind::Nothing)
    {
        return {};
    }

    if (m_disk.kind(work("")) != Kind::Folder)
    {
        return "Remove this first: " + work("");
    }

    if (m_disk.kind(work("old")) == Kind::Folder)
    {
        if (std::string why = bringBack(""); !why.empty())
        {
            return why;
        }
    }

    m_disk.removeTree(work("new"));
    return {};
}

std::string FolderSwap::open()
{
    const Kind what = m_disk.kind(m_folder);

    if (what != Kind::Nothing && what != Kind::Folder)
    {
        return "This is no folder: " + m_folder;
    }

    if (std::string why = recover(); !why.empty())
    {
        return why;
    }

    if (what == Kind::Nothing)
    {
        if (!m_disk.makeFolder(m_folder))
        {
            return "Can't make the folder " + m_folder;
        }

        m_made.push_back(m_folder);
    }

    for (const std::string& folder : { work(""), work("new"), work("old") })
    {
        if (m_disk.kind(folder) != Kind::Folder && !m_disk.makeFolder(folder))
        {
            return "Can't write to " + m_folder;
        }
    }

    return {};
}

std::string FolderSwap::fresh(const std::string& path, std::string* at)
{
    *at = work("new/" + path);

    return m_disk.makeFolders(work("new"), parentOf(path), nullptr) ? "" : "Can't make the folder of " + *at;
}

std::string FolderSwap::take(const std::string& path)
{
    const std::string from = m_disk.join(m_folder, path);
    const std::string to = work("old/" + path);
    const Kind what = m_disk.kind(from);

    if (what == Kind::Nothing)
    {
        return {};
    }

    if (what != Kind::File)
    {
        return "This is in the way: " + from;
    }

    if (!m_disk.makeFolders(work("old"), parentOf(path), nullptr) || !m_disk.move(from, to))
    {
        return "In use: " + from + ". Close the application first.";
    }

    m_moves.emplace_back(from, to);
    return {};
}

std::string FolderSwap::makeFolder(const std::string& path)
{
    return m_disk.makeFolders(m_folder, path, &m_made) ? "" : "Can't make the folder " + m_disk.join(m_folder, path);
}

std::string FolderSwap::put(const std::string& path)
{
    const std::string from = work("new/" + path);
    const std::string to = m_disk.join(m_folder, path);

    if (std::string why = makeFolder(parentOf(path)); !why.empty())
    {
        return why;
    }

    if (!m_disk.move(from, to))
    {
        return "Can't write " + to;
    }

    m_moves.emplace_back(from, to);
    return {};
}

void FolderSwap::undo()
{
    for (; !m_moves.empty(); m_moves.pop_back())
    {
        m_disk.move(m_moves.back().second, m_moves.back().first);
    }

    m_disk.removeTree(work("new"));

    // Not with what is in it: whatever couldn't be put back is still somebody's
    if (m_disk.kind(work("old")) == Kind::Nothing || bringBack("").empty())
    {
        m_disk.removeFolder(work(""));
    }

    for (; !m_made.empty(); m_made.pop_back())
    {
        m_disk.removeFolder(m_made.back());
    }
}

bool FolderSwap::commit()
{
    std::string gone = work("gone");

    for (int i = 2; m_disk.kind(gone) != Kind::Nothing; ++i)
    {
        gone = work("gone" + std::to_string(i)); // one before is still in use
    }

    // From here on nothing comes back: an attempt that is cut off now leaves only litter
    m_disk.move(work("old"), gone);
    m_moves.clear();
    m_made.clear();
    return m_disk.removeTree(work(""));
}

} // namespace updraft::plain_setup
