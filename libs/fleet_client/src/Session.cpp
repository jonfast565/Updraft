#include "updraft/fleet_client/Session.h"

#include "updraft/base/Origin.h"
#include "updraft/base/Text.h"

namespace updraft::fleet_client
{

Session Session::read(const base::Json& a, const std::string& token)
{
    Session session;
    session.token = a["token"].asString().empty() ? token : a["token"].asString();
    session.shared = a["shared"].asBool();
    session.user = a["user"].asString();
    session.displayName = a["display_name"].asString();
    session.role = a["role"].asString();
    session.method = a["method"].asString();
    session.owes = a["owes"].asString();
    session.operatorKey = a["operator_key"].asString();
    session.secondFactor = a["two_factor"].asBool();
    session.hasPassword = a["has_password"].asBool();
    session.recoveryCodesLeft = int(a["recovery_codes_left"].asInt());
    session.renewIn = a["renew_in"].integer();

    return session;
}

int Session::rank(const std::string& role)
{
    return role == "admin" ? 3 : role == "operator" ? 2 : role == "viewer" ? 1 : 0;
}

bool Session::may(const std::string& needed) const
{
    return owes.empty() && rank(role) >= rank(needed);
}

std::string Session::label() const
{
    if (shared)
    {
        return "Shared admin token";
    }

    return displayName.empty() ? user : displayName + " (" + user + ")";
}

} // namespace updraft::fleet_client
