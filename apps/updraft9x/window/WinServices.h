#pragma once
#include "updraft/lite/Programs.h"

#include <string>

namespace updraft::win9x {

// NT's services, for the few that an administrator named: how one is, and restarting it with the rights of whoever sits there.
class WinServices {
public:
    static lite::Program about(const std::string &name);
    static std::string restart(const std::string &name);   // "" or why not
};

} // namespace updraft::win9x
