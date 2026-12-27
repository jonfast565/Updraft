#include "updraft/agent/VmHost.h"

#include "updraft/agent/VmSource.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"

#include <chrono>
#include <filesystem>
#include <system_error>
#include <thread>

namespace updraft::agent
{

using base::Fs;
using base::Text;

std::string VmHost::lastLine(const std::string& text)
{
    const std::string t = Text::trimmed(text);
    const std::size_t nl = t.find_last_of('\n');
    return nl == std::string::npos ? t : t.substr(nl + 1);
}

VmSource VmHost::source(const std::string& id)
{
    const auto files = space(id);
    return files ? VmSource{ -1, files->total(), files->freeBytes } : VmSource{};
}

void VmHost::sleep(int milliseconds)
{
    std::this_thread::sleep_for(std::chrono::milliseconds(milliseconds));
}

VmHost::Exec VmHost::processExec(int timeoutMs, std::function<bool()> leave, bool plainWords, Variables variables)
{
    if (plainWords)
    {
        variables.push_back({ "LC_ALL", "C" });
    }

    return [timeoutMs, leave = std::move(leave), variables = std::move(variables)](const std::string& program,
                                                                                   const std::vector<std::string>& args)
    {
        base::Process::Options o;
        o.timeoutMs = timeoutMs;
        o.mergeStderr = false;
        o.captureStderr = true;
        o.leave = leave;

        if (!variables.empty())
        {
            o.environment = base::Environment::system();
        }

        for (const auto& [name, value] : variables)
        {
            o.environment->insert(name, value);
        }

        o.stopAtExit = true; // vmrun start leaves the VM's process holding its pipes
        return base::Process::run(program, args, o);
    };
}

std::string VmHost::failure(const std::string& what, const base::Process::Outcome& o)
{
    if (!o.started)
    {
        return what + ": could not start (" + o.error + ")";
    }

    if (o.timedOut)
    {
        return what + ": timed out";
    }

    const std::string said = lastLine(o.errorOutput.empty() ? o.output : o.errorOutput);
    return what + ": exit " + std::to_string(o.exitCode) +
           (said.empty() ? "" : " (" + Text::leftUtf16(said, 300) + ")");
}

std::string VmHost::takeDisk(const std::string& from, const std::string& to)
{
    std::error_code ec;
    std::filesystem::rename(Fs::path(from), Fs::path(to), ec);
    return ec ? "cannot move the disk into the VM's folder: " + ec.message() : std::string();
}

} // namespace updraft::agent
