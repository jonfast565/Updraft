// +--------------------------------------------------------------------------------------------------+
// | File:        BootMark.h                                                                          |
// | Description: One boot of this machine, so that it can be told afterwards whether there was       |
// |              another one since.                                                                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/machine_facts/Export.h"

#include <cstdint>
#include <string>

namespace updraft::agent
{

// One boot of this machine, so that it can be told afterwards whether there was another one since.
struct UPDRAFT_MACHINE_FACTS_EXPORT BootMark
{
    std::string id;            // the kernel's own id of this boot; "" where it has none (Windows)
    std::int64_t uptimeMs = 0; // since the machine started

    static BootMark now();
    // Never a guess: where there is no id, only a clock that started again counts.
    static bool another(const BootMark& then, const BootMark& now);
};

} // namespace updraft::agent
