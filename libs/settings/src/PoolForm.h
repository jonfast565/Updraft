// +--------------------------------------------------------------------------------------------------+
// | File:        PoolForm.h                                                                          |
// | Description: The form for vms.pools: VMs that exist for one build, made without a person inside  |
// |              these limits.                                                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-02                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/settings/SettingShape.h"

namespace updraft::settings
{

// The form for vms.pools: VMs that exist for one build, made without a person inside these limits.
class PoolForm
{
public:
    static SettingShape shape();

private:
    static std::string words(const base::Json& pool); // "my-org, 3 at a time"
};

} // namespace updraft::settings
