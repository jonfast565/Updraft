// +--------------------------------------------------------------------------------------------------+
// | File:        ApprovedBy.h                                                                        |
// | Description: Who approved a command, established by the verifier from the signatures and the     |
// |              trust file on this machine: never from anything typed into the command or said by   |
// |              the server.                                                                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet/Approver.h"
#include "updraft/fleet/Export.h"

#include <string>
#include <vector>

namespace updraft::fleet
{

// Who approved a command, established by the verifier from the signatures and the trust file on this machine: never
// from anything typed into the command or said by the server.
struct UPDRAFT_FLEET_EXPORT ApprovedBy
{
    std::vector<Approver>
        approvers; // in the order of the trust file: the order in the envelope is the relay's to choose
    std::vector<std::string> keys() const; // of all of them
    std::string describe() const;          // for the person at the screen: "Alex from IT and Sam"
};

} // namespace updraft::fleet
