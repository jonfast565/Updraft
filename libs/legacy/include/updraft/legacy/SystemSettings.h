// +--------------------------------------------------------------------------------------------------+
// | File:        SystemSettings.h                                                                    |
// | Description: The settings below `system` on an old computer: files, registry values and NT's     |
// |              services, kept by the agent's own SystemKeeper.                                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/legacy/Export.h"
#include "updraft/legacy/Host.h"
#include "updraft/legacy/SystemAccess.h"
#include "updraft/model/SystemKeeper.h"

#include <string>
#include <string_view>

namespace updraft::legacy
{

// The settings below `system` on an old computer: files, registry values and NT's services, kept by the agent's own
// SystemKeeper.
class UPDRAFT_LEGACY_EXPORT SystemSettings
{
public:
    static bool possible(std::string_view path, const Host& host);           // a setting below `system`
    static SystemKeeper::Parts parts(Host& host, const std::string& folder); // `folder`: the client's own
};

} // namespace updraft::legacy
