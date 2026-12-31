#include "LaunchdSession.h"

#include "updraft/base/Fs.h"
#include "updraft/base/Platform.h"
#include "updraft/fleet_setup/ServerUnit.h"

#include <chrono>
#include <thread>

namespace updraft::fleet_setup
{

std::string LaunchdSession::file() const
{
    return home() + "/Library/LaunchAgents/" + ServerUnit::kLaunchd + ".plist";
}

std::string LaunchdSession::unit(const Spec& s) const
{
    return ServerUnit::launchd(s);
}

std::string LaunchdSession::begin()
{
    return launchctl({ "bootstrap", domain(), file() });
}

void LaunchdSession::stop()
{
    launchctl({ "bootout", domain() + "/" + ServerUnit::kLaunchd });
    base::Fs::remove(file());
}

std::string LaunchdSession::domain()
{
    return "gui/" + std::to_string(base::Platform::userId());
}

std::string LaunchdSession::launchctl(const std::vector<std::string>& args)
{
    return run("/bin/launchctl", args);
}

std::string LaunchdSession::again()
{
    constexpr int kTries = 40; // launchd refuses while the one before is still ending

    launchctl({ "bootout", domain() + "/" + ServerUnit::kLaunchd });

    std::string why;

    for (int i = 0; i < kTries; ++i)
    {
        if (why = launchctl({ "bootstrap", domain(), file() }); why.empty())
        {
            return {};
        }

        std::this_thread::sleep_for(std::chrono::milliseconds(500));
    }

    return why;
}

} // namespace updraft::fleet_setup
