// +--------------------------------------------------------------------------------------------------+
// | File:        Account.h                                                                           |
// | Description: One account on the fleet server: role, sign-in methods, second factor and company   |
// |              identity.                                                                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/accounts/Export.h"
#include "updraft/accounts/Role.h"

#include <cstdint>
#include <string>

namespace updraft::accounts
{

struct Account
{
    std::string id; // random, never reused: what sessions and other tables refer to
    std::string name;
    std::string displayName;
    Role role = Role::Viewer;
    bool rolePinned = false; // an admin set the role by hand; a company sign-in then leaves it alone
    bool enabled = true;
    std::string password;       // Argon2id text, "" = no password sign-in
    bool mustChange = false;    // the password was handed out by an admin
    std::string totpSecret;     // raw; "" = none
    bool totpConfirmed = false; // a code from it was typed, so it counts
    // the identity at a company's provider, "" = none
    std::string issuer;
    std::string subject;
    std::string operatorKey; // the fingerprint of this person's signing key; for people to read, nothing trusts it
    // Unix seconds, 0 = never
    std::int64_t created = 0;
    std::int64_t lastSignIn = 0;

    bool secondFactor() const { return totpConfirmed && !totpSecret.empty(); }

    // Can sign in without a company's provider.
    bool localAdmin() const { return enabled && role == Role::Admin && !password.empty(); }
};

} // namespace updraft::accounts
