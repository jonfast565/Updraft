#include "updraft/agent/ReportFacts.h"
#include "updraft/base/Crypto.h"

#include <array>

namespace updraft::agent {

std::string ReportFacts::machineHash(std::string_view publicKey, std::string_view machineId)
{
    std::string input(publicKey);
    input += '|';
    input += machineId;
    return base::Crypto::sha256Hex(input).substr(0, 32);
}

std::string ReportFacts::errorCode(std::string_view error)
{
    static constexpr std::array<std::string_view, 4> kPhases = {"resolve", "verify", "download", "preflight"};
    if (error.empty()) return {};
    const std::string_view head = error.substr(0, error.find(':'));
    if (error == "cancelled" || error == "download: cancelled" || error == "resolve: cancelled") return "cancelled";   // somebody stopped it: no failure
    for (const auto phase : kPhases)
        if (head == phase) return std::string(phase);
    if (error.starts_with("health check")) return "health";
    return "install";
}

} // namespace updraft::agent
