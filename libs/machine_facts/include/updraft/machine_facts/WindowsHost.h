// +--------------------------------------------------------------------------------------------------+
// | File:        WindowsHost.h                                                                       |
// | Description: The registry of a Windows computer, and what else has to be known of it.            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/machine_facts/Export.h"
#include "updraft/uds/RegistryStore.h"

#include <functional>
#include <memory>
#include <optional>
#include <string>

namespace updraft::agent
{

// The registry of a Windows computer, and what else has to be known of it.
struct UPDRAFT_MACHINE_FACTS_EXPORT WindowsHost
{
    std::shared_ptr<uds::RegistryStore> registry;
    bool managed = false; // in a domain or under device management, whose rules use the same values
    std::function<bool()> restartDue = []
    {
        return false;
    }; // wantRestart() was called since Windows started
    std::function<void()> wantRestart = [] {};
    std::function<bool()> updatesOff = []
    {
        return false;
    }; // the service of Windows Update is switched off

    base::Json get(const std::string& key,
                   const std::string& name) const; // {"type", "data"} or {"none": whether the key is there}
    std::string put(const std::string& key, const std::string& name,
                    const base::Json& value) const; // what get() said before
    std::optional<std::int64_t> number(const std::string& key, const std::string& name) const;
};

} // namespace updraft::agent
