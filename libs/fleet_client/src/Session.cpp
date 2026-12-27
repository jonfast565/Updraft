#include "updraft/fleet_client/Session.h"

#include "updraft/base/Origin.h"
#include "updraft/base/Text.h"

namespace updraft::fleet_client
{

Session Session::read(const base::Json& a, const std::string& token)
{
    Session s;
    s.token = a["token"].asString().empty() ? token : a["token"].asString();
    s.shared = a["shared"].asBool();
    s.user = a["user"].asString();
    s.displayName = a["display_name"].asString();
    s.role = a["role"].asString();
    s.method = a["method"].asString();
    s.owes = a["owes"].asString();
    s.operatorKey = a["operator_key"].asString();
    s.secondFactor = a["two_factor"].asBool();
    s.hasPassword = a["has_password"].asBool();
    s.recoveryCodesLeft = int(a["recovery_codes_left"].asInt());
    s.renewIn = a["renew_in"].integer();
    return s;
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
