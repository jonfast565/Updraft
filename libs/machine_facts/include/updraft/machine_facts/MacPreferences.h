// +--------------------------------------------------------------------------------------------------+
// | File:        MacPreferences.h                                                                    |
// | Description: Library/Preferences through `defaults`, so that programs that run see it at once.   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/machine_facts/Export.h"
#include "updraft/machine_facts/SystemHost.h"

#include <string>

namespace updraft::agent
{

// /Library/Preferences through `defaults`, so that programs that run see it at once.
class UPDRAFT_MACHINE_FACTS_EXPORT MacPreferences
{
public:
    explicit MacPreferences(const SystemHost& host)
        : m_host(host)
    {}

    struct Value
    {
        bool read = true;
        base::Json now;
    }; // {"type", "value"}, or null when there is none; read: false = that can't be told

    Value get(const std::string& file, const std::string& key) const;
    std::string set(const std::string& file, const std::string& key, const base::Json& value) const; // null removes it
    bool managed(const std::string& file, const std::string& key) const; // a profile decides it

private:
    static bool saysNone(const std::string& said);
    const SystemHost& m_host;
};

} // namespace updraft::agent
