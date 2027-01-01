// +--------------------------------------------------------------------------------------------------+
// | File:        SessionProof.h                                                                      |
// | Description: What a machine signs at the start of a session, with the key it joined the fleet    |
// |              with: what the session is for, which one it is, both one-time keys, and which       |
// |              machine this is.                                                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet/Export.h"

#include <string>
#include <string_view>

namespace updraft::fleet
{

// What a machine signs at the start of a session, with the key it joined the fleet with: what the session is for, which
// one it is, both one-time keys, and which machine this is. So the relay cannot pose as the machine, and no session's
// answer is of use in another.
struct UPDRAFT_FLEET_EXPORT SessionProof
{
    enum class Use
    {
        Desktop,
        Terminal,
        Manage,
        Files
    };
    static std::string text(std::string_view session, std::string_view viewerKey, std::string_view hostKey,
                            std::string_view machineId, Use use = Use::Desktop);
    static bool approvedBy(std::string_view machineKey, std::string_view signature, std::string_view text);
};

} // namespace updraft::fleet
