// +--------------------------------------------------------------------------------------------------+
// | File:        Registry.h                                                                          |
// | Description: The database kinds that can be opened, each found by the scheme of its address.     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/db/Database.h"

#include <map>
#include <mutex>

namespace updraft::db
{

class Registry
{
public:
    static Registry& instance()
    {
        static Registry registry;

        return registry;
    }

    void add(const std::string& scheme, Database::Factory f)
    {
        std::lock_guard guard(m_lock);

        m_factories[scheme] = std::move(f);
    }

    Database::Factory find(const std::string& scheme)
    {
        std::lock_guard guard(m_lock);
        const auto it = m_factories.find(scheme);

        return it == m_factories.end() ? nullptr : it->second;
    }

private:
    std::mutex m_lock;
    std::map<std::string, Database::Factory> m_factories;
};

} // namespace updraft::db
