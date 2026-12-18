#pragma once
#include "updraft/agent/Export.h"

#include <string>
#include <string_view>

namespace updraft::agent {

// The privacy-preserving pieces of a fleet report.
class UPDRAFT_AGENT_EXPORT ReportFacts {
public:
    // 32 hex characters of SHA-256(publisher key | machine id): stable per publisher, unlinkable across publishers.
    static std::string machineHash(std::string_view publicKey, std::string_view machineId);
    // The phase a job failed in, never the error text (it can contain paths): resolve, verify, download, preflight,
    // health, cancelled or install. Empty for no error.
    static std::string errorCode(std::string_view error);
};

} // namespace updraft::agent
