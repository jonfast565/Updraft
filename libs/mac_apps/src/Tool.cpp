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
    const Process::Outcome outcome = ask(program, args, limits);

    if (outcome.cancelled)
    {
        return "cancelled; nothing was changed";
    }

    if (outcome.timedOut)
    {
        return failed + ": it took more than " + std::to_string(limits.timeoutMs / 60000) + " minutes";
    }

    if (outcome.ok())
    {
        return {};
    }

    const std::string said = Text::trimmedUnicode(Text::sanitizeUtf8(outcome.started ? outcome.output : outcome.error));

    return failed + (said.empty() ? std::string() : " (" + Text::rightUtf16(said, 200) + ")");
}

} // namespace updraft::mac_apps
