// +--------------------------------------------------------------------------------------------------+
// | File:        SavedSession.h                                                                      |
// | Description: What a program remembers between runs, in the system's secret store by server       |
// |              address.                                                                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet_client/Export.h"
#include "updraft/secret_store/SecretStore.h"

#include <optional>
#include <string>

namespace updraft::fleet_client
{

// What a program remembers between runs, in the system's secret store by server address. Nothing of it goes anywhere
// else.
class UPDRAFT_FLEET_CLIENT_EXPORT SavedSession
{
public:
    static std::optional<std::string> token(secret_store::SecretStore& store, const std::string& server);
    static bool keep(secret_store::SecretStore& store, const std::string& server, const std::string& token);
    static void forget(secret_store::SecretStore& store, const std::string& server);
    // The shared admin token: also kept apart, so that signing in as a person and out again does not lose it.
    static std::optional<std::string> sharedToken(secret_store::SecretStore& store, const std::string& server);
    static bool keepShared(secret_store::SecretStore& store, const std::string& server, const std::string& token);
    static void forgetShared(secret_store::SecretStore& store, const std::string& server);
    // The device token the server gave this user here. It signs nobody in; it keeps guessers elsewhere from using up
    // this device's tries. It outlives a sign-out.
    static std::string device(secret_store::SecretStore& store, const std::string& server, const std::string& user);
    static void keepDevice(secret_store::SecretStore& store, const std::string& server, const std::string& user,
                           const std::string& device);
    static std::string
    origin(const std::string& server); // "https://fleet.example.com:8444", so spellings do not matter

private:
    static std::optional<std::string> readToken(secret_store::SecretStore& store, const std::string& kind,
                                                const std::string& at);
};

} // namespace updraft::fleet_client
