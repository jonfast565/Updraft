// +--------------------------------------------------------------------------------------------------+
// | File:        WindowsUpdates.h                                                                    |
// | Description: Windows installs its updates by itself unless a policy says otherwise.              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/Export.h"
#include "updraft/agent/WindowsValues.h"
#include "updraft/model/SystemItem.h"

namespace updraft::agent
{

// Windows installs its updates by itself unless a policy says otherwise. Updates that are held or paused have values of
// their own and stay so.
class UPDRAFT_AGENT_EXPORT WindowsUpdates : public WindowsValues
{
public:
    using WindowsValues::WindowsValues;
    Seen look(const SystemItem& item) override;
    Done apply(const SystemItem& item, const base::Json& now) override;

private:
    const char* key() const override { return "SOFTWARE\\Policies\\Microsoft\\Windows\\WindowsUpdate\\AU"; }
};

} // namespace updraft::agent
