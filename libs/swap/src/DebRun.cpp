#include "DebRun.h"

#include "updraft/base/Fs.h"

#include <algorithm>
#include <chrono>
#include <thread>

namespace updraft::selfswap
{

using base::Fs;

base::Process::Outcome DebRun::start(const std::string& program, const std::vector<std::string>& args) const
{
    base::Environment env = base::Environment::scrubbed("linux");

    env.insert("PATH", "/usr/sbin:/usr/bin:/sbin:/bin");
    env.insert("LC_ALL", "C");
    env.insert("DEBIAN_FRONTEND", "noninteractive");
    env.insert("NEEDRESTART_SUSPEND", "1");
    env.insert("UPDRAFT_SELF_UPDATE", "1"); // the package leaves it to this helper to start the agent

    base::Process::Options options;
    options.timeoutMs = 30 * 60 * 1000;
    options.workingDir = "/";
    options.environment = env;

    return base::Process::run(program, args, options);
}

std::string DebRun::run(const std::string& file, Way way, std::vector<std::string>*) const
{
    const std::string log = m_dir.packageLog(m_plan.format, way == Way::Back);

    std::vector<std::string> args
    {
        "-y", "-q", "-o", "DPkg::Lock::Timeout=" + std::to_string(m_plan.busyMs / 1000), "-o",
        "Dpkg::Options::=--force-confdef", "-o", "Dpkg::Options::=--force-confold"
    };

    if (way == Way::Back)
    {
        args.insert(args.end(), { "--allow-downgrades", "--reinstall" }); // the new one may be there only in part
    }

    args.insert(args.end(), { "install", file });

    const auto done = start(m_plan.installer, args);

    Fs::writeFileAtomic(log, done.output);

    if (done.ok())
    {
        return {};
    }

    if (way == Way::Back)
    {
        return forcedBack(file, log);
    }

    return !done.started   ? "cannot start apt-get: " + done.error
           : done.timedOut ? "apt-get took too long"
                           : "apt-get ended with " + std::to_string(done.exitCode) + " (see " + log + ")";
}

// apt-get does nothing at all after a dpkg that was cut short. dpkg itself does, and what this version needs was here
// with it before.
std::string DebRun::forcedBack(const std::string& file, const std::string& log) const
{
    const auto began = std::chrono::steady_clock::now();
    const std::string dpkg = Fs::utf8(Fs::path(m_plan.installer).parent_path() / "dpkg");
    while (true)
    {
        const auto done = start(dpkg, { "--force-downgrade", "--force-confdef", "--force-confold", "-i", file });

        Fs::writeFileAtomic(log, done.output);

        if (done.ok())
        {
            return {};
        }

        // most likely another installation has the lock
        if (std::chrono::steady_clock::now() - began >= std::chrono::milliseconds(m_plan.busyMs))
        {
            return "dpkg ended with " + std::to_string(done.exitCode) + " (see " + log + ")";
        }

        std::this_thread::sleep_for(std::chrono::milliseconds(std::min(m_plan.busyMs, 5000)));
    }
}

} // namespace updraft::selfswap
