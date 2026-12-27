// The commands that change files and folders.
#include "Installed.h"
#include "Script.h"

#include "updraft/base/Text.h"
#include "updraft/uds/IniText.h"
#include "updraft/uds/JsonPath.h"
#include "updraft/uds/SystemFolders.h"

#include <algorithm>

namespace updraft::legacy
{

using base::Json;
using base::Text;
using uds::IniText;
using uds::JsonPath;
using Kind = Ground::Kind;

// The folders on the way to this one that are not there yet, the outermost first.
std::vector<std::string> Script::newFolders(const std::string& folder) const
{
    std::vector<std::string> out;

    for (std::string at = folder; !at.empty() && !m_ground.there(at); at = Ground::folderOf(at))
    {
        out.insert(out.begin(), at);
    }

    return out;
}

void Script::takesAway(const std::string& path, Json::Array* undo, std::map<std::string, std::string>* backups)
{
    const std::string backup = m_journal.backup();
    undo->push_back(Journal::restoreFile(path, backup));
    (*backups)[path] = backup;
}

std::string Script::put(const std::vector<Place>& files)
{
    Json::Array undo;
    std::map<std::string, std::string> backups;
    std::set<std::string> folders;
    std::set<std::string> fresh;
    std::string why;

    for (const Place& p : files)
    {
        for (const std::string& f : newFolders(Ground::folderOf(p.to)))
        {
            if (folders.insert(f).second)
            {
                undo.push_back(Journal::removeFolder(f));
            }
        }

        if (isFolder(p.to))
        {
            return p.to + " is a folder";
        }

        if (fresh.count(p.to) || backups.count(p.to))
        {
            continue;
        }

        if (m_ground.there(p.to))
        {
            takesAway(p.to, &undo, &backups);
        }
        else
        {
            undo.push_back(Journal::removeFile(p.to));
            fresh.insert(p.to);
        }
    }

    if (!m_journal.record(std::move(undo), &why))
    {
        return why;
    }

    const std::string own = m_ground.script(m_ground.host.program());
    for (const Place& p : files)
    {
        std::string sha;
        const std::int64_t before = m_progress.done();
        m_ground.copied = nullptr;

        if (p.payload)
        {
            m_ground.copied = [this](std::int64_t n)
            {
                m_progress.add(n);
            };
        }

        const bool ready =
            Text::equalsIgnoreCase(p.to, own) &&
            m_ground.copy(p.from, m_journal.fresh(), p.payload, &sha); // whole, before this client's own file goes

        if (!m_ground.makeFolder(Ground::folderOf(p.to)))
        {
            return "cannot create the folder " + Ground::folderOf(p.to);
        }

        if (const auto found = backups.find(p.to); found != backups.end())
        {
            if (!m_ground.move(p.to, found->second))
            {
                return p.to + " is in use: close it and try again";
            }

            backups.erase(found);
        }
        else if (m_ground.there(p.to) && !m_ground.remove(p.to))
        {
            return "cannot replace " + p.to;
        }

        if (!(ready && m_ground.move(m_journal.fresh(), p.to)) && !m_ground.copy(p.from, p.to, p.payload, &sha))
        {
            return "cannot write " + p.to + " (is the disk full?)";
        }

        if (!sha.empty() && !p.sha256.empty() && sha != p.sha256)
        {
            return p.to + " was not written as it should be";
        }

        if (p.mode >= 0 && !m_ground.setMode(p.to, p.mode))
        {
            return "cannot change the permissions of " + p.to;
        }

        if (p.payload)
        {
            m_progress.reach(before + p.size); // the system may have copied it by itself
        }

        note("file", p.to, p.payload ? (sha.empty() ? m_ground.sha256(p.to) : sha) : std::string());
    }

    for (const std::string& f : folders)
    {
        note("dir", f);
    }

    return {};
}

std::string Script::folder(const std::string& path)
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

    if (Ground::inside(path, var("INSTDIR")))
    {
        note("dir", path);
    }

    return {};
}

std::string Script::store(const std::string& path, const std::string& bytes)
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

std::optional<std::string> Script::text(const std::string& path, std::string* why) const
{
    return m_ground.there(path) ? m_ground.read(path, why) : std::optional<std::string>(std::string());
}

bool Script::remove(const std::vector<std::string>& paths, std::string* why)
{
    Json::Array undo;
    std::map<std::string, std::string> backups;

    for (const std::string& p : paths)
    {
        if (m_ground.there(p) && !isFolder(p))
        {
            takesAway(p, &undo, &backups);
        }
    }

    if (!m_journal.record(std::move(undo), why))
    {
        return false;
    }

    for (const auto& [path, backup] : backups)
    {
        if (!m_ground.move(path, backup))
        {
            *why = path + " is in use: close it and try again";
            return false;
        }
    }

    return true;
}

bool Script::removeFolders(const std::vector<std::string>& paths, std::string* why)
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
    }

    return true;
}

std::string Script::tree(const std::string& at, std::vector<std::string>* folders,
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

std::string Script::setOutPath(const Call& c)
{
    const std::string text = path(c.a[0]);
    const std::string why = folder(text);

    if (why.empty())
    {
        set("OUTDIR", text);
    }

    return why;
}

std::string Script::createDirectory(const Call& c)
{
    return folder(path(c.a[0]));
}

std::string Script::file(const Call& c)
{
    std::vector<Place> files;

    for (const Json& e : c.data.array())
    {
        if (e.contains("dir"))
        {
            if (const std::string why = folder(path(e["dir"].asString())); !why.empty())
            {
                return why;
            }

            continue;
        }

        const auto item = m_package.items.find(e["src"].asString());

        if (item == m_package.items.end() || item->second.file.empty())
        {
            return e["src"].asString() + " is not in the package";
        }

        const std::string to = path(e["dest"].asString());
        const std::string name = m_ground.computer.nameFor(m_ground.native(item->second.file), Ground::nameOf(to));
        files.push_back(
        {
            item->second.file, Ground::folderOf(to) + "/" + name, int(e["mode"].integer().value_or(-1)), true,
            e["sha256"].asString(), item->second.size
        });
    }

    return put(files);
}

std::string Script::deleteFile(const Call& c)
{
    const std::string text = path(c.a[0]);

    if (isFolder(text))
    {
        return text + " is a folder (use RMDir)";
    }

    std::string why;
    remove({ text }, &why);
    return why;
}

std::string Script::rmDir(const Call& c)
{
    const std::string text = path(c.a[0]);

    if (!m_ground.there(text))
    {
        return {};
    }

    if (!isFolder(text))
    {
        return text + " is not a folder";
    }

    std::vector<std::string> folders{ text };
    std::vector<std::string> files;
    std::string why = tree(text, &folders, &files);

    if (!why.empty())
    {
        return why;
    }

    if (!c.has("r"))
    {
        return folders.size() + files.size() > 1 ? text + " is not empty (use /r)"
                                                 : (removeFolders({ text }, &why), why);
    }

    if (uds::SystemFolders::isOne(text) || std::count(text.begin(), text.end(), '/') < 2 || text == var("HOME") ||
        text == var("PROGRAMFILES"))
    {
        return "will not remove all of " + text;
    }

    if (remove(files, &why))
    {
        removeFolders(folders, &why);
    }

    return why.empty() && m_ground.there(text) ? "cannot remove " + text : why;
}

std::string Script::rename(const Call& c)
{
    const std::string from = path(c.a[0]);
    const std::string to = path(c.a[1]);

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

    if (const std::string why = folder(Ground::folderOf(to)); !why.empty())
    {
        return why;
    }

    std::string why;
    if (!m_journal.record({ Journal::moveBack(from, to) }, &why))
    {
        return why;
    }

    if (!(isFolder(from) ? m_ground.rename(from, to) : m_ground.move(from, to)))
    {
        return "cannot rename " + from;
    }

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
    return {};
}

std::string Script::copyFiles(const Call& c)
{
    const std::string from = path(c.a[0]);
    const std::string to = path(c.a[1]);

    if (isFile(from))
    {
        return put(
        {
            {
                from,
                isFolder(to) ? to + "/" + Ground::nameOf(from) : to,
                m_ground.computer.mode(m_ground.native(from)),
                false,
                {}
            }
        });
    }

    if (!isFolder(from))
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

    if (const std::string why = tree(from, &folders, &files); !why.empty())
    {
        return why;
    }

    for (const std::string& f : folders)
    {
        if (const std::string why = folder(to + f.substr(from.size())); !why.empty())
        {
            return why;
        }
    }

    std::vector<Place> places;

    for (const std::string& f : files)
    {
        if (!isFile(f))
        {
            return "will not copy the link " + f;
        }

        places.push_back({ f, to + f.substr(from.size()), m_ground.computer.mode(m_ground.native(f)), false, {} });
    }

    return put(places);
}

std::string Script::chmod(const Call& c)
{
    const std::string text = path(c.a[0]);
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

std::string Script::symlink(const Call& c)
{
    const std::string link = path(c.a[1]);

    if (m_ground.kind(link) == Kind::Link && m_ground.computer.linkTarget(m_ground.native(link)) == c.a[0])
    {
        note("link", link);
        return {};
    }

    if (m_ground.there(link))
    {
        return link + " exists already";
    }

    if (const std::string why = folder(Ground::folderOf(link)); !why.empty())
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

    note("link", link);
    return {};
}

std::string Script::fileWrite(const Call& c)
{
    const std::string currentPath = path(c.a[0]);
    std::string why;
    const auto before = c.has("append") ? text(currentPath, &why) : std::optional<std::string>(std::string());
    return before ? store(currentPath, *before + c.a[1]) : why;
}

std::string Script::fileReplace(const Call& c)
{
    const std::string currentPath = path(c.a[0]);
    std::string why;

    if (c.a[1].empty())
    {
        return "the text to find is empty";
    }

    if (!isFile(currentPath))
    {
        return currentPath + " does not exist";
    }

    const auto before = text(currentPath, &why);

    if (!before)
    {
        return why;
    }

    return Text::contains(*before, c.a[1]) ? store(currentPath, Text::replaceAll(*before, c.a[1], c.a[2]))
                                           : std::string();
}

std::string Script::writeIni(const Call& c)
{
    const std::string currentPath = path(c.a[0]);
    std::string why;

    if (c.a[1].empty() || c.a[2].empty())
    {
        return "a section and a key are needed";
    }

    const auto before = text(currentPath, &why);

    if (!before)
    {
        return why;
    }

    IniText ini = IniText::parse(*before);
    ini.set(c.a[1], c.a[2], c.a[3]);
    return store(currentPath, ini.serialize());
}

std::string Script::deleteIni(const Call& c)
{
    const std::string currentPath = path(c.a[0]);
    std::string why;
    const auto before = text(currentPath, &why);

    if (!before)
    {
        return why;
    }

    IniText ini = IniText::parse(*before);
    return ini.get(c.a[1], c.a[2]) ? (ini.remove(c.a[1], c.a[2]), store(currentPath, ini.serialize())) : std::string();
}

std::string Script::readIni(const Call& c)
{
    const std::string currentPath = path(c.a[1]);
    std::string why;
    const auto now = text(currentPath, &why);
    result(c.a[0], now ? IniText::parse(*now).get(c.a[2], c.a[3]) : std::nullopt);
    return {};
}

std::string Script::jsonSet(const Call& c)
{
    const std::string currentPath = path(c.a[0]);
    std::string why;
    const auto at = JsonPath::parse(c.a[1], &why);
    auto value = at ? JsonPath::value(c.a[2], &why) : std::nullopt;

    if (!value)
    {
        return why;
    }

    const auto before = text(currentPath, &why);

    if (!before)
    {
        return why;
    }

    auto doc = m_ground.there(currentPath) ? JsonPath::document(*before, &why) : std::optional<Json>(Json::Object{});

    if (!doc)
    {
        return currentPath + " is not valid JSON: " + why;
    }

    return at->set(*doc, std::move(*value), &why) ? store(currentPath, JsonPath::write(*doc)) : why;
}

std::string Script::jsonGet(const Call& c)
{
    std::string why;
    const auto at = JsonPath::parse(c.a[2], &why);

    if (!at)
    {
        return why;
    }

    const std::string currentPath = path(c.a[1]);
    const auto now = isFile(currentPath) ? text(currentPath, &why) : std::nullopt;
    const auto doc = now ? JsonPath::document(*now, &why) : std::nullopt;
    const Json* json = doc ? at->get(*doc) : nullptr;
    result(c.a[0], json ? std::optional<std::string>(JsonPath::text(*json)) : std::nullopt);
    return {};
}

std::string Script::ifFileExists(const Call& c)
{
    std::int64_t to = 0;
    const std::string& label = c.arg(m_ground.there(path(c.a[0])) ? 1 : 2);
    if (Text::toInt64(label, &to))
    {
        m_jump = int(to);
    }

    return {};
}

} // namespace updraft::legacy
