#include "MsiRun.h"

#include "updraft/base/Process.h"
#include "updraft/uds/SystemProbe.h"

#include <algorithm>
#include <chrono>
#include <thread>

namespace updraft::selfswap
{

int MsiRun::start(const std::vector<std::string>& args, std::string* why) const
{
    base::Process::Options options;
    options.timeoutMs = 30 * 60 * 1000;
    const auto done = base::Process::run(m_plan.installer, args, options);

    if (!done.started || done.timedOut)
    {
        *why = done.timedOut ? "Windows Installer took too long" : "cannot start Windows Installer: " + done.error;

        return -1;
    }

    return done.exitCode;
}

std::string MsiRun::run(const std::string& file, Way way, std::vector<std::string>* warnings) const
{
    constexpr int kBusy = 1618; // another installation is going on
    constexpr int kRestart = 3010;
    const std::string log = m_dir.packageLog(m_plan.format, way == Way::Back);

    std::vector<std::string> args
    {
        "/i", uds::SystemProbe::nativeSeparators(file), "/qn", "/norestart", "/l*v",
        uds::SystemProbe::nativeSeparators(log), "MSIRESTARTMANAGERCONTROL=Disable"
    };

    if (way == Way::Back)
    {
        args.push_back("GOBACK=1");
        args.push_back("REINSTALLMODE=amus"); // older files over newer ones, too
    }

    std::string why;
    int code = start(args, &why);

    const auto began = std::chrono::steady_clock::now();
    while (code == kBusy && std::chrono::steady_clock::now() - began < std::chrono::milliseconds(m_plan.busyMs))
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(std::min(m_plan.busyMs, 5000)));
        code = start(args, &why);
    }

    if (code == kRestart)
    {
        warnings->push_back("Windows Installer wants a restart to finish");
    }

    if (code == 0 || code == kRestart)
    {
        return {};
    }

    return !why.empty()    ? why
           : code == kBusy ? "another installation was going on all the time"
                           : "Windows Installer ended with " + std::to_string(code) + " (see " + log + ")";
}

} // namespace updraft::selfswap
