#include "updraft/agent_sessions/SessionApp.h"

#include "system/ScreenSession.h"

#include "updraft/base/AppPaths.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Process.h"
#include "updraft/mac_apps/AppBundle.h"

namespace updraft::agent
{

using base::AppPaths;
using base::Fs;
using base::Process;

std::string SessionApp::program(const std::string& agentDir)
{
    const ScreenSession& session = ScreenSession::here();

    for (const std::string& way : session.appPlaces())
    {
        if (const std::string clean = Fs::cleanPath(agentDir + way); !agentDir.empty() && Fs::existsAny(clean))
        {
            return clean;
        }
    }

    for (const std::string& folder : session.appFolders())
    {
        const auto about = mac_apps::AppBundle::read(folder + "/Updraft.app");
        if (about && about->identifier == "com.updraft.app")
        {
            return folder + "/Updraft.app";
        }
    }

    return {};
}

std::string SessionApp::start(Scope scope, const std::string& ipcName)
{
    const std::string app = program(Process::executableDir());

    if (app.empty())
    {
        return "the Updraft app is not installed beside the agent";
    }

    std::vector<std::string> args;

    if (ipcName != AppPaths::ipcSocketName(scope))
    {
        args = { "--socket", ipcName };
    }

    if (scope == Scope::System)
    {
        return startFor(app, args);
    }

    return ScreenSession::here().open(app, args);
}

std::string SessionApp::startFor(const std::string& program, const std::vector<std::string>& args)
{
    return ScreenSession::here().startFor(program, args);
}

} // namespace updraft::agent
