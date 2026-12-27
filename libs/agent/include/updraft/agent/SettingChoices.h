// +--------------------------------------------------------------------------------------------------+
// | File:        SettingChoices.h                                                                    |
// | Description: What this computer has for the settings that name something of it, so that a person |
// |              chooses instead of typing (`updraftd setting-choices`).                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/Export.h"
#include "updraft/base/Json.h"

namespace updraft::agent
{

// What this computer has for the settings that name something of it, so that a person chooses instead of typing
// (`updraftd setting-choices`). It asks the system's tools and takes a moment: never on an agent's loop. Nobody needs
// special rights for it.
class UPDRAFT_AGENT_EXPORT SettingChoices
{
public:
    // {"self_service.services": ["ssh.service"], "self_service.admin": ["anna"], "netboot.interface": ["en0"], ...}, by
    // setting
    static base::Json here();

private:
    static base::Json services();
    static base::Json accounts();
    static base::Json interfaces();
    static base::Json addresses();
    static base::Json shells();
    static base::Json managers();
};

} // namespace updraft::agent
