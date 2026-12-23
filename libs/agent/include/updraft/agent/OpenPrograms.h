#pragma once
#include "updraft/agent/Export.h"

#include <string>

namespace updraft::agent {

// Which programs are open right now, by where their file is. macOS only; elsewhere none is ever seen.
class UPDRAFT_AGENT_EXPORT OpenPrograms {
public:
    // Whether any program in this folder is running, such as an application or one of its helpers.
    static bool under(const std::string &folder);
};

} // namespace updraft::agent
