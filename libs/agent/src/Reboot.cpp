#include "updraft/agent/Reboot.h"

#include "restart/RestartTool.h"

#include "updraft/base/Process.h"
#include "updraft/base/Text.h"

namespace updraft::agent
{

std::vector<std::string> Reboot::command()
{
    return RestartTool::here().command();
}

std::string Reboot::run()
{
    const std::vector<std::string> argv = command();

    if (argv.empty())
    {
        return "no tool to restart this machine with";
    }

    base::Process::Options options;
    options.timeoutMs = 20000;
    options.maxOutput = 16 * 1024;
    const auto result = base::Process::run(argv.front(), { argv.begin() + 1, argv.end() }, options);

    if (result.ok())
    {
        return {};
    }

    if (!result.started)
    {
        return argv.front() + " could not start";
    }

    const std::string said = base::Text::trimmed(result.output);

    return argv.front() + (result.timedOut ? " did not answer" : " ended with " + std::to_string(result.exitCode)) +
           (said.empty() ? "" : ": " + said);
}

bool Reboot::wanted()
{
    return RestartTool::here().wanted();
}

} // namespace updraft::agent
