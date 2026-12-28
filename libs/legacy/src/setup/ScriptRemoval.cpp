// Taking an installed package away again: its script's un.* functions, then everything its install left here.
#include "Installed.h"
#include "Script.h"

#include <algorithm>

namespace updraft::legacy
{

// A script that stops, or anything that can't be taken away, ends it, and the journal puts all of it back.
bool Script::takeAway(const std::string& dir, const std::set<Installed>& items, std::string* why)
{
    m_goes = true;
    set("INSTDIR", dir);
    set("OUTDIR", dir);
    m_folderVars.push_back("INSTDIR");

    Flow flow = call("un.onInit");

    if (flow == Flow::Next)
    {
        flow = call("un.onUninstall");
    }

    if (flow != Flow::Next)
    {
        *why = m_why.empty() ? "Its script stopped the removal" : m_why;

        return false;
    }

    std::vector<std::string> files;
    std::vector<std::string> folders;

    for (const Installed& i : items)
    {
        if (i.kind == "file" || i.kind == "link")
        {
            files.push_back(i.target);
        }
        else if (i.kind == "dir")
        {
            folders.push_back(i.target);
        }
        else if (!removeValue(i.target, i.meta, why))
        {
            return false;
        }
    }

    if (!remove(files, why) || !removeFolders(folders, why))
    {
        return false;
    }

    if (call("un.onUninstSuccess") != Flow::Fail)
    {
        return true;
    }

    *why = m_why;

    return false;
}

// With the value goes a key that is empty then.
bool Script::removeValue(const std::string& key, const std::string& name, std::string* why)
{
    Registry* registry = m_ground.computer.registry();
    const auto before = registry ? registry->read(key, name) : std::nullopt;

    if (!before)
    {
        return true;
    }

    if (!m_journal.record({ Journal::key(key, true), Journal::value(key, name, before) }, why))
    {
        return false;
    }

    if (!registry->remove(key, name))
    {
        *why = "cannot change " + key;

        return false;
    }

    log("Removed", "value", key, name);

    if (registry->names(key).empty() && registry->keys(key).empty())
    {
        registry->removeKey(key);
    }

    return true;
}

} // namespace updraft::legacy
