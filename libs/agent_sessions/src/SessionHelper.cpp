#include "updraft/agent_sessions/SessionHelper.h"

#include "system/ScreenSession.h"

#include "updraft/base/Fs.h"

namespace updraft::agent
{

using base::Fs;

std::string SessionHelper::program(const std::string& agentDir)
{
    for (const std::string& way : ScreenSession::here().helperPlaces())
    {
        if (const std::string clean = Fs::cleanPath(agentDir + way); !agentDir.empty() && Fs::existsAny(clean))
        {
            return clean;
        }
    }

    return {};
}

std::string SessionHelper::passFile(const std::string& ipcName)
{
    return ipcName + ".pass";
}

std::string SessionHelper::start(const std::string& ipcName, const std::string& pass)
{
    return ScreenSession::here().startHelper(ipcName, pass);
}

std::string SessionHelper::pressAttention()
{
    return ScreenSession::here().pressAttention();
}

void SessionHelper::lockScreen()
{
    ScreenSession::here().lock();
}

std::string SessionHelper::prepare(const std::string& ipcName, bool on)
{
    return ScreenSession::here().prepareHelper(ipcName, on);
}

} // namespace updraft::agent
