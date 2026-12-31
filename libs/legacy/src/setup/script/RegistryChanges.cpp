#include "RegistryChanges.h"

#include <optional>
#include <utility>
#include <vector>

namespace updraft::legacy
{

std::string RegistryChanges::write(const std::string& key, const std::string& name, const RegValue& value)
{
    Registry* registry = m_ground.computer.registry();

    if (!registry)
    {
        return "this system has no registry";
    }

    if (key.empty())
    {
        return "that is no registry key";
    }

    base::Json::Array undo;

    for (std::string k = key; k.find('\\') != std::string::npos && !registry->exists(k); k.resize(k.rfind('\\')))
    {
        undo.insert(undo.begin(), Journal::key(k, false));
    }

    undo.push_back(Journal::value(key, name, registry->read(key, name)));

    std::string why;
    if (!m_journal.record(std::move(undo), &why))
    {
        return why;
    }

    if (!registry->write(key, name, value))
    {
        return "cannot write " + key;
    }

    m_files.note("reg", key, name);
    return {};
}

std::string RegistryChanges::removeValue(const std::string& key, const std::string& name)
{
    Registry* registry = m_ground.computer.registry();

    if (!registry || key.empty())
    {
        return "that is no registry key";
    }

    const auto before = registry->read(key, name);
    std::string why;

    if (!before)
    {
        return {};
    }

    if (!m_journal.record({ Journal::value(key, name, before) }, &why))
    {
        return why;
    }

    return registry->remove(key, name) ? std::string() : "cannot change " + key;
}

std::string RegistryChanges::removeKey(const std::string& top)
{
    Registry* registry = m_ground.computer.registry();

    if (!registry || top.find('\\') == std::string::npos)
    {
        return "that is no registry key";
    }

    if (!registry->exists(top))
    {
        return {};
    }

    std::vector<std::string> keys{ top };

    for (std::size_t i = 0; i < keys.size(); ++i)
    {
        for (const std::string& sub : registry->keys(keys[i]))
        {
            keys.push_back(keys[i] + "\\" + sub);
        }
    }

    base::Json::Array undo; // undone from the end: the keys, then their values

    for (const std::string& k : keys)
    {
        for (const std::string& n : registry->names(k))
        {
            undo.push_back(Journal::value(k, n, registry->read(k, n)));
        }
    }

    for (auto k = keys.rbegin(); k != keys.rend(); ++k)
    {
        undo.push_back(Journal::key(*k, true));
    }

    std::string why;
    if (!m_journal.record(std::move(undo), &why))
    {
        return why;
    }

    for (auto k = keys.rbegin(); k != keys.rend(); ++k)
    {
        for (const std::string& n : registry->names(*k))
        {
            registry->remove(*k, n);
        }

        if (!registry->removeKey(*k))
        {
            return "cannot remove " + *k;
        }
    }

    return {};
}

// With the value goes a key that is empty then.
bool RegistryChanges::takeAway(const std::string& key, const std::string& name, std::string* why)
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

    m_files.log("Removed", "value", key, name);

    if (registry->names(key).empty() && registry->keys(key).empty())
    {
        registry->removeKey(key);
    }

    return true;
}

} // namespace updraft::legacy
