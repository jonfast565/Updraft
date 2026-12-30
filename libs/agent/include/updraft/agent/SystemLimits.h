// +--------------------------------------------------------------------------------------------------+
// | File:        SystemLimits.h                                                                      |
// | Description: What the agent can't do on each kind of system, whoever asks and whatever is        |
// |              allowed.                                                                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/Export.h"
#include "updraft/base/Platform.h"
#include "updraft/fleet/Abilities.h"

namespace updraft::agent
{

// What the agent can't do on each kind of system, whoever asks and whatever is allowed. Whoever brings a part of the
// agent to a system, or a part that some system can't have, changes this table along with it.
class UPDRAFT_AGENT_EXPORT SystemLimits
{
public:
    static fleet::Abilities of(base::Os os);
};

} // namespace updraft::agent
