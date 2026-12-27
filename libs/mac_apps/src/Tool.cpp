#include "updraft/mac_apps/Tool.h"

#include "updraft/base/Text.h"

namespace updraft::mac_apps
{

using base::Process;
using base::Text;

Process::Outcome Tool::ask(const std::string& program, const std::vector<std::string>& args, Process::Options limits)
{
    limits.environment = base::Environment::scrubbed("macos");

    if (limits.maxOutput == 0)
    {
        limits.maxOutput = 1 << 20;
    }

    return Process::run(program, args, limits);
}

std::string Tool::run(const std::string& program, const std::vector<std::string>& args, const std::string& failed,
                      const Process::Options& limits)
{
    const Process::Outcome r = ask(program, args, limits);

    if (r.cancelled)
    {
        return "cancelled; nothing was changed";
    }

    if (r.timedOut)
    {
        return failed + ": it took more than " + std::to_string(limits.timeoutMs / 60000) + " minutes";
    }

    if (r.ok())
    {
        return {};
    }

    const std::string said = Text::trimmedUnicode(Text::sanitizeUtf8(r.started ? r.output : r.error));
    return failed + (said.empty() ? std::string() : " (" + Text::rightUtf16(said, 200) + ")");
}

} // namespace updraft::mac_apps
