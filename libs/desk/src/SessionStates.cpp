#include "updraft/desk/SessionStates.h"

namespace updraft::desk
{

std::string SessionStates::name(SessionState s)
{
    switch (s)
    {
    case SessionState::Active:
        return "active";
    case SessionState::Secure:
        return "secure";
    case SessionState::Locked:
        return "locked";
    case SessionState::NoUser:
        return "no-user";
    case SessionState::Unknown:
        return "unknown";
    }

    return "unknown";
}

} // namespace updraft::desk
