// +--------------------------------------------------------------------------------------------------+
// | File:        AccountsOptions.h                                                                   |
// | Description: How the server's accounts work, and who hears of what happens to them.              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/accounts/AccountEvent.h"
#include "updraft/accounts/OidcProvider.h"
#include "updraft/accounts/RateLimiter.h"
#include "updraft/accounts/SsoConfig.h"
#include "updraft/base/PasswordHash.h"
#include "updraft/httpserver/Request.h"

#include <cstdint>
#include <functional>
#include <optional>
#include <string>

// How the server's accounts work, and who hears of what happens to them.
struct AccountsOptions
{
    bool https = false;   // else sign-in and sessions work from this machine only
    bool mcp = false;     // filled in by the server: whether /mcp is there, for whoever makes a key
    std::string signInAt; // the same: the address of /mcp that programs can sign in to, "" = only with a key
    std::optional<updraft::accounts::SsoConfig> sso;
    updraft::accounts::AccountEventSink events; // sign-ins, failures, changes
    std::function<void(const updraft::http::Request&, bool signedIn, const std::string& why)>
        refused; // turned away: not signed in, or not that role
    updraft::base::PasswordHash::Cost passwordCost;
    std::int64_t idleSeconds = 12 * 3600;
    std::int64_t absoluteSeconds = 7 * 24 * 3600;
    // tests
    std::function<std::int64_t()> now; // Unix seconds
    updraft::accounts::RateLimiter::Clock clock;
    updraft::accounts::OidcProvider::Fetch fetch;
};
