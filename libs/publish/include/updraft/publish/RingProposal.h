// +--------------------------------------------------------------------------------------------------+
// | File:        RingProposal.h                                                                      |
// | Description: What approving the next ring would do, before anybody approves.                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/publish/Export.h"

#include <string>
#include <vector>

namespace updraft::publish
{

// What approving the next ring would do, before anybody approves.
struct UPDRAFT_PUBLISH_EXPORT RingProposal
{
    std::string summary; // "Raises acme-app 2.1.0 on stable from 5% to 25% (adds about 40 machines)."
    std::vector<std::string> warnings;
    std::vector<std::string> machines; // command plans: whom it goes to
    std::string problem;               // why it can't be approved at all ("" = it can)
};

} // namespace updraft::publish
