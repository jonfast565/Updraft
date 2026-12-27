// +--------------------------------------------------------------------------------------------------+
// | File:        Phases.h                                                                            |
// | Description: The phase names written to state.json.                                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/swap/Export.h"
#include "updraft/swap/Phase.h"

#include <optional>
#include <string>
#include <string_view>

namespace updraft::selfswap
{

// The phase names written to state.json.
class UPDRAFT_SWAP_EXPORT Phases
{
public:
    static std::string name(Phase p);
    static std::optional<Phase> parse(std::string_view s);
    static bool isTerminal(Phase p);
};

} // namespace updraft::selfswap
