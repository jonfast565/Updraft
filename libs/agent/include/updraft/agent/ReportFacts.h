// +--------------------------------------------------------------------------------------------------+
// | File:        ReportFacts.h                                                                       |
// | Description: The privacy-preserving pieces of a fleet report.                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/Export.h"

#include <string>
#include <string_view>

namespace updraft::agent
{

// The privacy-preserving pieces of a fleet report.
class UPDRAFT_AGENT_EXPORT ReportFacts
{
public:
    // 32 hex characters of SHA-256(root key | machine id): stable in one fleet, unlinkable across fleets.
    // The phase a job failed in, never the error text (it can contain paths): resolve, verify, download, preflight,
    // health, cancelled or install. Empty for no error.
    static std::string errorCode(std::string_view error);
};

} // namespace updraft::agent
