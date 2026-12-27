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

std::string SavedSession::origin(const std::string& server)
{
    return base::Origin::of(server);
}

namespace
{

std::optional<std::string> readToken(secret_store::SecretStore& store, const std::string& kind, const std::string& at)
{
    auto t = at.empty() ? std::nullopt : store.get(kind + at);
    return t && !t->empty() && t->find_first_of("\r\n") == std::string::npos ? t : std::nullopt;
}

}

std::optional<std::string> SavedSession::token(secret_store::SecretStore& store, const std::string& server)
{
    return readToken(store, "session ", origin(server));
}

std::optional<std::string> SavedSession::sharedToken(secret_store::SecretStore& store, const std::string& server)
{
    return readToken(store, "admin token ", origin(server));
}

void SavedSession::forgetShared(secret_store::SecretStore& store, const std::string& server)
{
    store.remove("admin token " + origin(server));
}

bool SavedSession::keepShared(secret_store::SecretStore& store, const std::string& server, const std::string& token)
{
    const std::string at = origin(server);
    return !at.empty() &&
           (sharedToken(store, server) == token || store.keep("admin token " + at, token, "Updraft Fleet admin token"));
}

bool SavedSession::keep(secret_store::SecretStore& store, const std::string& server, const std::string& token)
{
    const std::string at = origin(server);
    return !at.empty() && store.set("session " + at, token);
}

void SavedSession::forget(secret_store::SecretStore& store, const std::string& server)
{
    store.remove("session " + origin(server));
}

std::string SavedSession::device(secret_store::SecretStore& store, const std::string& server, const std::string& user)
{
    return store.get("device " + base::Text::lower(user) + " " + origin(server)).value_or(std::string());
}

void SavedSession::keepDevice(secret_store::SecretStore& store, const std::string& server, const std::string& user,
                              const std::string& device)
{
    if (!device.empty())
    {
        store.set("device " + base::Text::lower(user) + " " + origin(server), device);
    }
}

} // namespace updraft::fleet_client
