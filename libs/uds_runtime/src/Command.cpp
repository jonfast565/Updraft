#include "Command.h"

#include "updraft/base/Process.h"

#include <climits>

namespace updraft::uds
{

bool Command::split(const std::string& cmd, Command* out, std::string* err)
{
    std::vector<std::string> parts = base::Process::splitCommand(cmd);

    if (parts.empty())
    {
        *err = "empty command";

        return false;
    }

    out->program = parts.front();
    out->args.assign(parts.begin() + 1, parts.end());
    return true;
}

} // namespace updraft::uds
