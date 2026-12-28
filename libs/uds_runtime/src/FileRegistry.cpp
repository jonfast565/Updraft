#include "FileRegistry.h"

#include "updraft/base/Fs.h"
#include "updraft/uds/Registry.h"
#include "updraft/uds/RegistryStore.h"
#include "updraft/uds/RegValue.h"

namespace updraft::uds
{

bool FileRegistry::load(std::string* err)
{
    if (!base::Fs::existsAny(m_path))
    {
        return true;
    }

    std::string why;

    const auto text = base::Fs::readFile(m_path, 64u << 20, &why);
    const auto parsed = text ? base::Json::parse(*text, &why) : std::nullopt;
    if (parsed && Registry::treeFromJson(*parsed, &m_tree))
    {
        return true;
    }

    if (err)
    {
        *err =
            m_path + " is not a registry file (" + (why.empty() ? "unexpected shape" : why) + "); it is left as it is";
    }

    return false;
}

bool FileRegistry::get(const std::string& key, const std::string& name, RegValue* out)
{
    const auto found = m_tree.find(Registry::fold(key));

    if (found == m_tree.end())
    {
        return false;
    }

    const auto otherFound = found->second.find(Registry::fold(name));

    if (otherFound == found->second.end())
    {
        return false;
    }

    if (out)
    {
        *out = otherFound->second;
    }

    return true;
}

bool FileRegistry::keyExists(const std::string& key)
{
    const std::string fold = Registry::fold(key);
    for (const auto& [k, vals] : m_tree)
    {
        if (under(k, fold))
        {
            return true;
        }
    }

    return false;
}

RegTree FileRegistry::snapshot(const std::string& key)
{
    RegTree out;

    const std::string fold = Registry::fold(key);
    for (const auto& [k, vals] : m_tree)
    {
        if (under(k, fold))
        {
            out.emplace(k, vals);
        }
    }

    return out;
}

bool FileRegistry::removeTree(const std::string& key, std::string* err)
{
    const std::string fold = Registry::fold(key);

    const auto matches = [&fold](const auto& entry)
    {
        return under(entry.first, fold);
    };

    std::erase_if(m_tree, matches);
    return save(err);
}

bool FileRegistry::removeKeyIfEmpty(const std::string& key)
{
    const std::string fold = Registry::fold(key);

    for (const auto& [k, vals] : m_tree)
    {
        if (k.starts_with(fold + '\\') || (k == fold && !vals.empty()))
        {
            return false;
        }
    }

    m_tree.erase(fold);
    return save(nullptr);
}

bool FileRegistry::save(std::string* err)
{
    if (m_tree.empty())
    {
        return !base::Fs::existsAny(m_path) || base::Fs::remove(m_path) || fail(err, "cannot remove " + m_path);
    }

    const std::size_t slash = m_path.rfind('/');

    return base::Fs::makeDirs(m_path.substr(0, slash), err) &&
           base::Fs::writeFileAtomic(m_path, Registry::treeToJson(m_tree).dump(4), err);
}

} // namespace updraft::uds
