#include "updraft/uds/Registry.h"
#include "Platform.h"

#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"

namespace updraft::uds
{

using base::Json;
using base::Text;

std::string Registry::fold(const std::string& s)
{
    return Text::lowerUnicode(s);
}

std::string Registry::key(const std::string& hiveIn, const std::string& subkey)
{
    const std::string hive = Text::lower(hiveIn);

    if (hive != "hklm" && hive != "hkcu" && hive != "hkcr")
    {
        return {};
    }

    std::string sub = Text::replaceAll(subkey, "/", "\\");

    while (!sub.empty() && sub.front() == '\\')
    {
        sub.erase(0, 1);
    }

    while (!sub.empty() && sub.back() == '\\')
    {
        sub.pop_back();
    }

    if (sub.find('\n') != std::string::npos || sub.find('\0') != std::string::npos ||
        sub.find("\\\\") != std::string::npos)
    {
        return {};
    }

    std::string h;

    for (const char c : hive)
    {
        h += char(c - 'a' + 'A');
    }

    return sub.empty() ? h : h + '\\' + sub;
}

Json Registry::treeToJson(const RegTree& t)
{
    Json o = Json::Object{};

    for (const auto& [k, vals] : t)
    {
        Json v = Json::Object{};

        for (const auto& [name, value] : vals)
        {
            v.set(name, Json().set("t", value.type).set("v", value.data));
        }

        o.set(k, std::move(v));
    }

    return o;
}

bool Registry::treeFromJson(const Json& j, RegTree* out)
{
    if (!j.isObject())
    {
        return false;
    }

    RegTree t;

    for (const auto& [k, vals] : j.object())
    {
        if (!vals.isObject())
        {
            return false;
        }

        auto& key = t[k];
        for (const auto& [name, v] : vals.object())
        {
            if (!v.isObject() || !v["t"].isString() || !v["v"].isString())
            {
                return false;
            }

            key[name] = { v["t"].asString(), v["v"].asString() };
        }
    }

    *out = std::move(t);
    return true;
}

namespace
{

bool under(const std::string& k, const std::string& prefix)
{
    return k == prefix || k.starts_with(prefix + '\\');
}

// The sandbox registry: one JSON file, rewritten atomically on every change.
class FileRegistry : public RegistryStore
{
public:
    explicit FileRegistry(std::string root)
        : m_path(std::move(root) + "/registry.json")
    {}

    bool load(std::string* err)
    {
        if (!base::Fs::existsAny(m_path))
        {
            return true;
        }

        std::string why;

        const auto text = base::Fs::readFile(m_path, 64u << 20, &why);
        const auto j = text ? Json::parse(*text, &why) : std::nullopt;
        if (j && Registry::treeFromJson(*j, &m_tree))
        {
            return true;
        }

        if (err)
        {
            *err = m_path + " is not a registry file (" + (why.empty() ? "unexpected shape" : why) +
                   "); it is left as it is";
        }

        return false;
    }

    bool get(const std::string& key, const std::string& name, RegValue* out) override
    {
        const auto k = m_tree.find(Registry::fold(key));

        if (k == m_tree.end())
        {
            return false;
        }

        const auto v = k->second.find(Registry::fold(name));

        if (v == k->second.end())
        {
            return false;
        }

        if (out)
        {
            *out = v->second;
        }

        return true;
    }

    bool set(const std::string& key, const std::string& name, const RegValue& v, std::string* err) override
    {
        m_tree[Registry::fold(key)][Registry::fold(name)] = v;
        return save(err);
    }

    bool removeValue(const std::string& key, const std::string& name, std::string* err) override
    {
        if (const auto k = m_tree.find(Registry::fold(key)); k != m_tree.end())
        {
            k->second.erase(Registry::fold(name));
        }

        return save(err);
    }

    bool keyExists(const std::string& key) override
    {
        const std::string p = Registry::fold(key);
        for (const auto& [k, vals] : m_tree)
        {
            if (under(k, p))
            {
                return true;
            }
        }

        return false;
    }

    RegTree snapshot(const std::string& key) override
    {
        RegTree out;

        const std::string p = Registry::fold(key);
        for (const auto& [k, vals] : m_tree)
        {
            if (under(k, p))
            {
                out.emplace(k, vals);
            }
        }

        return out;
    }

    bool removeTree(const std::string& key, std::string* err) override
    {
        const std::string p = Registry::fold(key);
        std::erase_if(m_tree,
                      [&p](const auto& entry)
                      {
                          return under(entry.first, p);
                      });
        return save(err);
    }

    bool restoreTree(const RegTree& tree, std::string* err) override
    {
        for (const auto& [k, vals] : tree)
        {
            m_tree[k] = vals;
        }

        return save(err);
    }

    bool removeKeyIfEmpty(const std::string& key) override
    {
        const std::string p = Registry::fold(key);

        for (const auto& [k, vals] : m_tree)
        {
            if (k.starts_with(p + '\\') || (k == p && !vals.empty()))
            {
                return false;
            }
        }

        m_tree.erase(p);
        return save(nullptr);
    }

private:
    // An empty registry is no file, so an uninstall that removes every key leaves the sandbox as it found it.
    bool save(std::string* err)
    {
        if (m_tree.empty())
        {
            return !base::Fs::existsAny(m_path) || base::Fs::remove(m_path) || fail(err, "cannot remove " + m_path);
        }

        const std::size_t slash = m_path.rfind('/');
        return base::Fs::makeDirs(m_path.substr(0, slash), err) &&
               base::Fs::writeFileAtomic(m_path, Registry::treeToJson(m_tree).dump(4), err);
    }

    static bool fail(std::string* err, const std::string& why)
    {
        if (err)
        {
            *err = why;
        }

        return false;
    }

    std::string m_path;
    RegTree m_tree;
};

} // namespace

#if !(defined(UPDRAFT_WINDOWS_SUPPORT) && defined(_WIN32))
std::unique_ptr<RegistryStore> openNativeRegistry(std::string* err)
{
    if (err)
    {
        *err = "the Windows registry is not available on this platform";
    }

    return nullptr;
}
#else
std::unique_ptr<RegistryStore> openNativeRegistry(std::string* err); // RegistryWin.cpp
#endif

std::unique_ptr<RegistryStore> Registry::open(const std::string& sysRoot, std::string* err)
{
    if (sysRoot.empty())
    {
        return openNativeRegistry(err);
    }

    auto r = std::make_unique<FileRegistry>(sysRoot);

    if (!r->load(err))
    {
        return nullptr;
    }

    return r;
}

Json Registry::valueUndo(const std::string& root, const std::string& key, const std::string& name, const RegValue* old,
                         bool keyExisted)
{
    return Json()
        .set("k", "reg_value")
        .set("root", root)
        .set("key", key)
        .set("name", name)
        .set("had", old != nullptr)
        .set("type", old ? old->type : std::string())
        .set("data", old ? old->data : std::string())
        .set("keyExisted", keyExisted);
}

Json Registry::treeUndo(const std::string& root, const RegTree& tree)
{
    return Json().set("k", "reg_tree").set("root", root).set("tree", treeToJson(tree));
}

std::string Registry::applyUndo(const Json& a)
{
    std::string err;
    const auto reg = open(a["root"].asString(), &err);

    if (!reg)
    {
        return err;
    }

    if (a["k"].asString() == "reg_tree")
    {
        RegTree tree;

        if (!treeFromJson(a["tree"], &tree))
        {
            return "the undo record's registry tree is damaged";
        }

        return reg->restoreTree(tree, &err) ? std::string() : err;
    }

    const std::string &key = a["key"].asString(), &name = a["name"].asString();

    if (a["had"].asBool())
    {
        return reg->set(key, name, { a["type"].asString(), a["data"].asString() }, &err) ? std::string() : err;
    }

    if (!reg->removeValue(key, name, &err))
    {
        return err;
    }

    if (!a["keyExisted"].asBool())
    {
        reg->removeKeyIfEmpty(key);
    }

    return {};
}

std::string applyPlatformUndo(const Json& action, bool* handled)
{
    *handled = true;
    const std::string& k = action["k"].asString();

    if (k == "reg_value" || k == "reg_tree")
    {
        return Registry::applyUndo(action);
    }

    if (k == "service_remove")
    {
        return SystemCommand::applyServiceRemove(action);
    }

    if (k == "os_cmd")
    {
        return SystemCommand::applyUndo(action);
    }

    if (k == "ls_default")
    {
        return LaunchServices::applyUndo(action);
    }

    *handled = false;
    return {};
}

} // namespace updraft::uds
