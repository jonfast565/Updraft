#include "updraft/agent/DeskEndpoint.h"

#include "updraft/ipc/Client.h"

#ifdef _WIN32
#include <windows.h>
#include <wtsapi32.h>
#elif defined(__APPLE__)
#include <sys/stat.h>
#else
#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"
#endif

namespace updraft::agent
{

#ifdef _WIN32
bool ConsoleUser::is(const ipc::Peer& peer)
{
    const DWORD active = WTSGetActiveConsoleSessionId();
    return peer.known && active != 0xFFFFFFFF && peer.session == std::int64_t(active);
}

// At the sign-in screen there is a console session, but it has no user. A locked one keeps its user.
bool ConsoleUser::nobody()
{
    const DWORD active = WTSGetActiveConsoleSessionId();

    if (active == 0xFFFFFFFF)
    {
        return false; // one is being attached or taken away
    }

    LPWSTR name = nullptr;

    DWORD bytes = 0;
    if (!WTSQuerySessionInformationW(WTS_CURRENT_SERVER_HANDLE, active, WTSUserName, &name, &bytes))
    {
        return false;
    }

    const bool none = !name || *name == L'\0';
    WTSFreeMemory(name);
    return none;
}
#elif defined(__APPLE__)
// The user logged in at the screen owns the console device (root at the login window).
bool ConsoleUser::is(const ipc::Peer& peer)
{
    struct stat st{};
    return peer.known && ::stat("/dev/console", &st) == 0 && st.st_uid != 0 && std::int64_t(st.st_uid) == peer.uid;
}

bool ConsoleUser::nobody()
{
    struct stat st{};
    return ::stat("/dev/console", &st) == 0 && st.st_uid == 0;
}
#else
// systemd-logind's record of the first seat; without it nobody can be told to be at the screen.
bool ConsoleUser::is(const ipc::Peer& peer)
{
    const auto seat = base::Fs::readFile("/run/systemd/seats/seat0", 64 * 1024);

    if (!seat || !peer.known)
    {
        return false;
    }

    for (const std::string& line : base::Text::split(*seat, '\n'))
    {
        if (line == "ACTIVE_UID=" + std::to_string(peer.uid))
        {
            return true;
        }
    }

    return false;
}

bool ConsoleUser::nobody()
{
    return false;
} // a login screen has a user of its own there
#endif

DeskEndpoint::DeskEndpoint(io::Reactor& reactor, DeskBroker& broker, Scope scope)
    : m_scope(scope),
      m_server(reactor,
               [&broker](const std::string& m, const base::Json& p)
               {
                   return broker.handle(m, p);
               })
{
    // strangers are not even kept connected; one tray app needs one connection, and a restarted one briefly two
    m_server.setAdmission(
        [this](const ipc::Peer& peer)
        {
            return authorize(m_scope, peer, &ConsoleUser::is);
        },
        4, 16);
    m_server.setAuthorizer(
        [this](const std::string&, const ipc::Peer& peer)
        {
            return authorize(m_scope, peer, &ConsoleUser::is);
        });
}

bool DeskEndpoint::listen(const std::string& agentName, std::string* err)
{
    m_server.setOpenToUsers(m_scope == Scope::System);
    return m_server.listen(ipc::Client::deskName(agentName), m_scope == Scope::System, err);
}

void DeskEndpoint::announce()
{
    m_server.broadcast("deskChanged", base::Json::Object());
}

std::string DeskEndpoint::authorize(Scope scope, const ipc::Peer& peer,
                                    const std::function<bool(const ipc::Peer&)>& atScreen)
{
    if (!peer.known)
    {
        return "refused: the caller could not be identified";
    }

    if (peer.sameUser)
    {
        return {};
    }

    if (scope == Scope::System && (peer.admin || atScreen(peer)))
    {
        return {};
    }

    return "refused: only the user at this machine's screen may share it";
}

} // namespace updraft::agent
