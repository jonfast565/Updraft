#include "ClientFolder.h"

namespace updraft::legacy
{

void ClientFolder::clear(bool own)
{
    for (const char* folder : { "work", "next", "undo", "inst", "icons", "msi" })
    {
        removeTree(m_folder + "/" + folder, 0);
    }

    for (const char* file :
    {
        "status.ini", "progress.ini", "settings.jsn", "settings.new", "config.new", "state.new", "seed.bin",
        "catalog.jsn", "catalog.sig", "updraft.ini", "install.log", "told.txt"
    })
    {
        m_ground.remove(m_folder + "/" + file);
    }

    if (own)
    {
        removeTree(m_folder + "/kept", 0);

        for (const char* file : { "config.jsn", "state.jsn", "state.bak" })
        {
            m_ground.remove(m_folder + "/" + file);
        }
    }

    const auto left = m_ground.list(m_folder);
    if (left && left->empty())
    {
        m_ground.removeFolder(m_folder);
    }
}

void ClientFolder::removeTree(const std::string& folder, int depth)
{
    constexpr int kDeepest = 16;
    const auto names = m_ground.kind(folder) == Ground::Kind::Folder ? m_ground.list(folder) : std::nullopt;

    if (!names || depth > kDeepest)
    {
        return;
    }

    for (const std::string& name : *names)
    {
        const std::string path = folder + "/" + name;
        if (m_ground.kind(path) == Ground::Kind::Folder)
        {
            removeTree(path, depth + 1);
        }
        else
        {
            m_ground.remove(path);
        }
    }

    m_ground.removeFolder(folder);
}

} // namespace updraft::legacy
