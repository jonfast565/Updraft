#include "OwnSession.h"

#include "updraft/base/Fs.h"
#include "updraft/base/Process.h"
#include "updraft/base/Text.h"
#include "updraft/fleet_setup/ServerUnit.h"

#include <cstdlib>
#include <thread>
#ifndef _WIN32
#include <unistd.h>
#endif

namespace updraft::fleet_setup
{

#if defined(__APPLE__) || defined(__linux__)
std::string OwnSession::problem() const
{
    if (home().empty())
    {
        return "This account has no home folder.";
    }

    if (base::Fs::existsAny(file()))
    {
        return "A fleet server is set up on this computer already.";
    }

#ifdef __linux__
    if (!run({ "--user", "show-environment" }).empty())
    {
        return "This needs systemd, which doesn't run here for your account.";
    }
#endif

    return {};
}

std::string OwnSession::replace(const Spec& s)
{
    if (const std::string why = write(s); !why.empty())
    {
        return why;
    }

#ifdef __APPLE__
    constexpr int kTries = 40; // launchd refuses while the one before is still ending

    run({ "bootout", domain() + "/" + ServerUnit::kLaunchd });

    std::string why;

    for (int i = 0; i < kTries; ++i)
    {
        if (why = run({ "bootstrap", domain(), file() }); why.empty())
        {
            return {};
        }

        std::this_thread::sleep_for(std::chrono::milliseconds(500));
    }

    return why;
#else
    const std::string why = run({ "--user", "daemon-reload" });

    return why.empty() ? run({ "--user", "restart", ServerUnit::kSystemd }) : why;
#endif
}

std::string OwnSession::start(const Spec& s)
{
    std::string why = write(s);

    if (!why.empty())
    {
        return why;
    }

#ifdef __APPLE__
    why = run({ "bootstrap", domain(), file() });
#else
    why = run({ "--user", "daemon-reload" });

    if (why.empty())
    {
        why = run({ "--user", "enable", "--now", ServerUnit::kSystemd });
    }
#endif

    if (!why.empty())
    {
        stop();
    }

    return why;
}

void OwnSession::stop()
{
#ifdef __APPLE__
    run({ "bootout", domain() + "/" + ServerUnit::kLaunchd });
    base::Fs::remove(file());
#else
    run({ "--user", "disable", "--now", ServerUnit::kSystemd });
    base::Fs::remove(file());
    run({ "--user", "daemon-reload" });
#endif
}

std::string OwnSession::write(const Spec& s)
{
    const std::string text = unit(s);
    std::string why;

    if (text.empty())
    {
        return "The server's path can't be used here.";
    }

    const bool written = base::Fs::makeDirs(base::Fs::utf8(base::Fs::path(file()).parent_path()), &why) &&
                         base::Fs::writeFileAtomic(file(), text, base::Fs::Access::KeepOrShared, &why);

    return written ? std::string() : why;
}

std::string OwnSession::run(const std::vector<std::string>& args)
{
#ifdef __APPLE__
    const char* tool = "/bin/launchctl";
#else
    const char* tool = "systemctl";
#endif
    base::Process::Options o;
    o.timeoutMs = 20000;
    const auto result = base::Process::run(tool, args, o);

    if (result.ok())
    {
        return {};
    }

    const std::string said = base::Text::trimmed(result.output);

    return said.empty() ? (result.error.empty() ? "The system did not start it." : result.error) : said;
}

#endif

} // namespace updraft::fleet_setup
