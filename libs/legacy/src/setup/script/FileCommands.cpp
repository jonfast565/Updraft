#include "FileCommands.h"

#include "../PackageFile.h"
#include "updraft/base/Text.h"
#include "updraft/uds/SystemFolders.h"

#include <algorithm>
#include <cstdint>
#include <vector>

namespace updraft::legacy
{

using base::Json;
using base::Text;
using Kind = Ground::Kind;

CommandGroup::Commands FileCommands::commands()
{
    return
    {
        { "SetOutPath", { by(this, &FileCommands::setOutPath) } },
        { "File", { by(this, &FileCommands::file) } },
        { "Delete", { by(this, &FileCommands::deleteFile) } },
        { "RMDir", { by(this, &FileCommands::rmDir) } },
        { "Rename", { by(this, &FileCommands::rename) } },
        { "CopyFiles", { by(this, &FileCommands::copyFiles) } },
        { "CreateDirectory", { by(this, &FileCommands::createDirectory) } },
        { "Chmod", { by(this, &FileCommands::chmod) } },
        { "Symlink", { by(this, &FileCommands::symlink) } },
    };
}

std::string FileCommands::setOutPath(const ScriptCall& c)
{
    const std::string text = m_state.path(c.a[0]);
    const std::string why = m_files.folder(text);

    if (why.empty())
    {
        m_state.set("OUTDIR", text);
    }

    return why;
}

std::string FileCommands::createDirectory(const ScriptCall& c)
{
    return m_files.folder(m_state.path(c.a[0]));
}

std::string FileCommands::file(const ScriptCall& c)
{
    std::vector<FileChanges::Place> files;

    for (const Json& entry : c.data.array())
    {
        if (const std::string why = addPlace(entry, &files); !why.empty())
        {
            return why;
        }
    }

    return m_files.put(files);
}

std::string FileCommands::addPlace(const Json& entry, std::vector<FileChanges::Place>* files)
{
    if (entry.contains("dir"))
    {
        return m_files.folder(m_state.path(entry["dir"].asString()));
    }

    const auto item = m_package.items.find(entry["src"].asString());

    if (item == m_package.items.end() || item->second.file.empty())
    {
        return entry["src"].asString() + " is not in the package";
    }

    const std::string to = m_state.path(entry["dest"].asString());
    const std::string name = m_ground.computer.nameFor(m_ground.native(item->second.file), Ground::nameOf(to));

    files->push_back(
    {
        item->second.file, Ground::folderOf(to) + "/" + name, int(entry["mode"].integer().value_or(-1)), true,
        entry["sha256"].asString(), item->second.size
    });
    return {};
}

std::string FileCommands::deleteFile(const ScriptCall& c)
{
    const std::string text = m_state.path(c.a[0]);

    if (m_files.isFolder(text))
    {
        return text + " is a folder (use RMDir)";
    }

    std::string why;

    m_files.remove({ text }, &why);
    return why;
}

std::string FileCommands::rmDir(const ScriptCall& c)
{
    const std::string text = m_state.path(c.a[0]);

    if (!m_ground.there(text))
    {
        return {};
    }

    if (!m_files.isFolder(text))
    {
        return text + " is not a folder";
    }

    std::vector<std::string> folders{ text };
    std::vector<std::string> files;
    std::string why = m_files.tree(text, &folders, &files);

    if (!why.empty())
    {
        return why;
    }

    if (!c.has("r"))
    {
        return folders.size() + files.size() > 1 ? text + " is not empty (use /r)"
                                                 : (m_files.removeFolders({ text }, &why), why);
    }

    if (uds::SystemFolders::isOne(text) || std::count(text.begin(), text.end(), '/') < 2 ||
        text == m_state.var("HOME") || text == m_state.var("PROGRAMFILES"))
    {
        return "will not remove all of " + text;
    }

    if (m_files.remove(files, &why))
    {
        m_files.removeFolders(folders, &why);
    }

    return why.empty() && m_ground.there(text) ? "cannot remove " + text : why;
}

std::string FileCommands::rename(const ScriptCall& c)
{
    const std::string from = m_state.path(c.a[0]);
    const std::string to = m_state.path(c.a[1]);

    if (uds::SystemFolders::isOne(from))
    {
        return "will not move " + from;
    }

    if (!m_ground.there(from))
    {
        return from + " does not exist";
    }

    if (m_ground.there(to))
    {
        return to + " exists already";
    }

    if (const std::string why = m_ground.computer.keeper(m_ground.native(from)); !why.empty())
    {
        return why;
    }

    if (const std::string why = m_files.folder(Ground::folderOf(to)); !why.empty())
    {
        return why;
    }

    std::string why;
    if (!m_journal.record({ Journal::moveBack(from, to) }, &why))
    {
        return why;
    }

    if (!(m_files.isFolder(from) ? m_ground.rename(from, to) : m_ground.move(from, to)))
    {
        return "cannot rename " + from;
    }

    m_files.renamed(from, to);
    return {};
}

std::string FileCommands::copyFiles(const ScriptCall& c)
{
    const std::string from = m_state.path(c.a[0]);
    const std::string to = m_state.path(c.a[1]);

    if (m_files.isFile(from))
    {
        return m_files.put(
        {
            {
                from,
                m_files.isFolder(to) ? to + "/" + Ground::nameOf(from) : to,
                m_ground.computer.mode(m_ground.native(from)),
                false,
                {}
            }
        });
    }

    if (!m_files.isFolder(from))
    {
        return from + " does not exist";
    }

    if (!c.has("r"))
    {
        return from + " is a folder (use /r)";
    }

    if (Ground::inside(to, from))
    {
        return "cannot copy " + from + " into itself";
    }

    std::vector<std::string> folders{ from };
    std::vector<std::string> files;

    if (const std::string why = m_files.tree(from, &folders, &files); !why.empty())
    {
        return why;
    }

    for (const std::string& f : folders)
    {
        if (const std::string why = m_files.folder(to + f.substr(from.size())); !why.empty())
        {
            return why;
        }
    }

    std::vector<FileChanges::Place> places;

    for (const std::string& f : files)
    {
        if (!m_files.isFile(f))
        {
            return "will not copy the link " + f;
        }

        places.push_back({ f, to + f.substr(from.size()), m_ground.computer.mode(m_ground.native(f)), false, {} });
    }

    return m_files.put(places);
}

std::string FileCommands::chmod(const ScriptCall& c)
{
    const std::string text = m_state.path(c.a[0]);
    const std::string own = m_ground.native(text);
    std::int64_t mode = 0;

    if (!Text::toInt64(c.a[1], &mode, 8) || mode < 0 || mode > 07777)
    {
        return "'" + c.a[1] + "' is no file mode";
    }

    if (!m_ground.there(text))
    {
        return text + " does not exist";
    }

    const int before = m_ground.computer.mode(own);

    if (before < 0)
    {
        return {}; // files have no permissions here
    }

    std::string why;
    if (!m_journal.record({ Journal::mode(text, before) }, &why))
    {
        return why;
    }

    return m_ground.setMode(text, int(mode) & 0777) ? std::string() : "cannot change the permissions of " + text;
}

std::string FileCommands::symlink(const ScriptCall& c)
{
    const std::string link = m_state.path(c.a[1]);

    if (m_ground.kind(link) == Kind::Link && m_ground.computer.linkTarget(m_ground.native(link)) == c.a[0])
    {
        m_files.note("link", link);
        return {};
    }

    if (m_ground.there(link))
    {
        return link + " exists already";
    }

    if (const std::string why = m_files.folder(Ground::folderOf(link)); !why.empty())
    {
        return why;
    }

    std::string why;
    if (!m_journal.record({ Journal::removeFile(link) }, &why))
    {
        return why;
    }

    if (!m_ground.makeLink(c.a[0], link))
    {
        return "cannot create " + link;
    }

    m_files.note("link", link);
    return {};
}

} // namespace updraft::legacy
