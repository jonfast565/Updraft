// +--------------------------------------------------------------------------------------------------+
// | File:        WindowsValues.h                                                                     |
// | Description: Several registry values that belong together.                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/machine_facts/Export.h"
#include "updraft/machine_facts/WindowsHost.h"
#include "updraft/model/SystemItem.h"
#include "updraft/model/SystemPart.h"

#include <map>
#include <string>
#include <vector>

namespace updraft::agent
{

// Several registry values that belong together. `now`: name -> what WindowsHost::get() says.
class UPDRAFT_MACHINE_FACTS_EXPORT WindowsValues : public SystemPart
{
public:
    explicit WindowsValues(WindowsHost host)
        : m_host(std::move(host))
    {}

    Done restore(const SystemItem& item, const base::Json& before) override;

protected:
    Done put(const char* key, const std::map<std::string, std::int64_t>& values);
    base::Json read(const char* key, const std::vector<std::string>& names) const;
    virtual const char* key() const = 0;
    WindowsHost m_host;
};

} // namespace updraft::agent
