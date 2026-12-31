// +--------------------------------------------------------------------------------------------------+
// | File:        WindowsScreenLock.h                                                                 |
// | Description: How long nobody has to touch it.                                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/machine_care/Export.h"
#include "updraft/machine_facts/WindowsValues.h"
#include "updraft/model/SystemItem.h"

namespace updraft::agent
{

// How long nobody has to touch it. Windows reads it when it starts.
class UPDRAFT_MACHINE_CARE_EXPORT WindowsScreenLock : public WindowsValues
{
public:
    using WindowsValues::WindowsValues;
    Seen look(const SystemItem& item) override;
    Done apply(const SystemItem& item, const base::Json& now) override;

private:
    const char* key() const override { return "SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Policies\\System"; }
};

} // namespace updraft::agent
