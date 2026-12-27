// +--------------------------------------------------------------------------------------------------+
// | File:        Session.h                                                                           |
// | Description: Someone signed in to a fleet server, as the server describes them.                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/fleet_client/Export.h"

#include <cstdint>
#include <optional>
#include <string>

namespace updraft::fleet_client
{

// Someone signed in to a fleet server, as the server describes them.
struct UPDRAFT_FLEET_CLIENT_EXPORT Session
{
    std::string token;   // the bearer token; a password-equivalent while it lasts
    bool shared = false; // the shared admin token instead of a person
    // role: "viewer", "operator", "admin"
    std::string user;
    std::string displayName;
    std::string role;
    std::string method; // "password" or "sso"
    std::string owes;   // "", "password" or "two-factor": to settle before anything else
    std::string operatorKey;
    bool secondFactor = false;
    bool hasPassword = false;
    int recoveryCodesLeft = 0;
    std::optional<std::int64_t> renewIn; // seconds until the company's provider must be asked again

    // From an answer of /admin/session...; `token` when the answer carries none.
    static Session read(const base::Json& answer, const std::string& token = {});
    bool may(const std::string& needed) const; // "viewer", "operator" or "admin"
    std::string label() const;                 // "Pat Person (pat)", "Shared admin token"
    static int rank(const std::string& role);
};

} // namespace updraft::fleet_client
