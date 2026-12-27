// +--------------------------------------------------------------------------------------------------+
// | File:        ClientGrant.h                                                                       |
// | Description: What somebody let a program do in their name on the sign-in page of /mcp (OAuth).   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/accounts/Export.h"
#include "updraft/accounts/KeyScope.h"

#include <cstdint>
#include <set>
#include <string>

namespace updraft::accounts
{

// What somebody let a program do in their name on the sign-in page of /mcp (OAuth). Like an access key, but the program
// holds a short-lived access token and a refresh token that is worth one use, and a company account can have one: its
// provider is asked at each renewal.
struct UPDRAFT_ACCOUNTS_EXPORT ClientGrant
{
    static constexpr std::size_t kMaxEach = 20;          // of one account; the one unused the longest makes room
    static constexpr std::int64_t kAccessLife = 15 * 60; // seconds
    static constexpr std::int64_t kIdle = 30 * 24 * 3600;
    static constexpr std::int64_t kLongest = 90 * 24 * 3600;

    std::string id;
    std::string account;
    std::string client; // who asked: its client id, the https address of its metadata document
    std::string name;   // "Claude Code (claude.ai)": what it calls itself, and the host that says so
    std::string backTo; // the host the answer went to
    // how the person signed in: "password" or "sso", as Session
    std::string method;
    std::string amr;
    std::set<KeyScope> scopes; // never KeyScope::Run
    std::int64_t created = 0;
    std::int64_t lastUsed = 0;
    std::int64_t expires = 0;
    std::string refresh; // the company provider's refresh token, sealed under the program's own; "" = none

    bool may(KeyScope s) const { return scopes.contains(s); }

    bool over(std::int64_t now) const { return now >= expires || now >= lastUsed + kIdle; }

    // What can be granted that way at all. Commands without a person need an access key that an admin made for it.
    static const std::set<KeyScope>& offered();
    static bool allowed(const std::set<KeyScope>& scopes); // read, and nothing that is not offered
};

} // namespace updraft::accounts
