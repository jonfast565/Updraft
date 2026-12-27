// +--------------------------------------------------------------------------------------------------+
// | File:        FileRegistry.h                                                                      |
// | Description: The sandbox registry: one JSON file, rewritten atomically on every change.          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/uds/Registry.h"
#include "updraft/uds/RegistryStore.h"
#include "updraft/uds/RegValue.h"

namespace updraft::uds
{

// The sandbox registry: one JSON file, rewritten atomically on every change.
class FileRegistry : public RegistryStore
{
    static bool under(const std::string& k, const std::string& prefix)
    {
        return k == prefix || k.starts_with(prefix + '\\');
    }

public:
    explicit FileRegistry(std::string root)
        : m_path(std::move(root) + "/registry.json")
    {}

    bool load(std::string* err);

    bool get(const std::string& key, const std::string& name, RegValue* out) override;

    bool set(const std::string& key, const std::string& name, const RegValue& v, std::string* err) override
    {
        m_tree[Registry::fold(key)][Registry::fold(name)] = v;
        return save(err);
    }

    bool removeValue(const std::string& key, const std::string& name, std::string* err) override
    {
        if (const auto found = m_tree.find(Registry::fold(key)); found != m_tree.end())
        {
            found->second.erase(Registry::fold(name));
        }

        return save(err);
    }

    bool keyExists(const std::string& key) override;

    RegTree snapshot(const std::string& key) override;

    bool removeTree(const std::string& key, std::string* err) override;

    bool restoreTree(const RegTree& tree, std::string* err) override
    {
        for (const auto& [k, vals] : tree)
        {
            m_tree[k] = vals;
        }

        return save(err);
    }

    bool removeKeyIfEmpty(const std::string& key) override;

private:
    // An empty registry is no file, so an uninstall that removes every key leaves the sandbox as it found it.
    bool save(std::string* err);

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

} // namespace updraft::uds
