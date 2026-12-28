#include "updraft/fleet_client/SavedSession.h"

#include "updraft/base/Origin.h"
#include "updraft/base/Text.h"

namespace updraft::fleet_client
{

std::string SavedSession::origin(const std::string& server)
{
    return base::Origin::of(server);
}

std::optional<std::string> SavedSession::readToken(secret_store::SecretStore& store, const std::string& kind,
                                                   const std::string& at)
{
    auto nullopt = at.empty() ? std::nullopt : store.get(kind + at);

    return nullopt && !nullopt->empty() && nullopt->find_first_of("\r\n") == std::string::npos ? nullopt : std::nullopt;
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
