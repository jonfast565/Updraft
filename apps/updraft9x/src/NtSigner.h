// +--------------------------------------------------------------------------------------------------+
// | File:        NtSigner.h                                                                          |
// | Description: Authenticode, by the agent's rules (libs/agent_run/src/Authenticode.cpp): the whole |
// |              chain has to hold, revocation included.                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <string>

namespace updraft::win9x
{

// Authenticode, by the agent's rules (libs/agent_run/src/Authenticode.cpp): the whole chain has to hold, revocation
// included. An old Windows without newer root certificates or SHA-2 (XP before SP3) refuses what 7 accepts; it never
// accepts more.
class NtSigner
{
public:
    static bool there();
    static std::string problem(const std::string& file, const std::string& subject); // "" = signed by `subject`
};

} // namespace updraft::win9x
