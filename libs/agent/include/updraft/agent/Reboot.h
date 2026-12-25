#pragma once
#include "updraft/agent/Export.h"

#include <cstdint>
#include <string>
#include <vector>

namespace updraft::agent {

// One boot of this machine, so that it can be told afterwards whether there was another one since.
struct UPDRAFT_AGENT_EXPORT BootMark {
    std::string id;              // the kernel's own id of this boot; "" where it has none (Windows)
    std::int64_t uptimeMs = 0;   // since the machine started

    static BootMark now();
    // Never a guess: where there is no id, only a clock that started again counts.
    static bool another(const BootMark &then, const BootMark &now);
};

// Restarts the machine through its own tool.
class UPDRAFT_AGENT_EXPORT Reboot {
public:
    static std::vector<std::string> command();   // absolute program and arguments
    static bool wanted();                        // the system says that an update waits for a restart; where it can't say so, never
    static std::string run();                    // "" when the tool took it, else what it said
};

} // namespace updraft::agent
