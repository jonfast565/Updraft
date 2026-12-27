#pragma once
#include "updraft/fleet_client/Export.h"
#include "updraft/base/Json.h"
#include "updraft/secret_store/SecretStore.h"

#include <cstdint>
#include <optional>
#include <string>

namespace updraft::fleet_client
{

// Someone signed in to a fleet server, as the server describes them.
struct UPDRAFT_FLEET_CLIENT_EXPORT Session
{
    std::string token;                   // the bearer token; a password-equivalent while it lasts
    bool shared = false;                 // the shared admin token instead of a person
    std::string user, displayName, role; // role: "viewer", "operator", "admin"
    std::string method;                  // "password" or "sso"
    std::string owes;                    // "", "password" or "two-factor": to settle before anything else
    std::string operatorKey;
    bool secondFactor = false, hasPassword = false;
    int recoveryCodesLeft = 0;
    std::optional<std::int64_t> renewIn; // seconds until the company's provider must be asked again

    // From an answer of /admin/session...; `token` when the answer carries none.
    static Session read(const base::Json& answer, const std::string& token = {});
    bool may(const std::string& needed) const; // "viewer", "operator" or "admin"
    std::string label() const;                 // "Pat Person (pat)", "Shared admin token"
    static int rank(const std::string& role);
};

// What a program remembers between runs, in the system's secret store by server address. Nothing of it goes anywhere else.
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
    // The device token the server gave this user here. It signs nobody in; it keeps guessers elsewhere from using up this
    // device's tries. It outlives a sign-out.
    static std::string device(secret_store::SecretStore& store, const std::string& server, const std::string& user);
    static void keepDevice(secret_store::SecretStore& store, const std::string& server, const std::string& user,
                           const std::string& device);
    static std::string
    origin(const std::string& server); // "https://fleet.example.com:8444", so spellings do not matter
};

} // namespace updraft::fleet_client
