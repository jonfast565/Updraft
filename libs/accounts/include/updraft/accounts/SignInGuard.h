// +--------------------------------------------------------------------------------------------------+
// | File:        SignInGuard.h                                                                       |
// | Description: Slows password and code guessing without giving anyone a way to lock an owner's     |
// |              known devices out: - the address (an IPv6 /64): 20 tries, then one every 45 s,      |
// |              whatever names it tries; the /48 around it, which one customer may hold whole: 60,  |
// |              then one every 15 s; - the account, over all addresses: 30 tries, then one every 30 |
// |              s.                                                                                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/accounts/RateLimiter.h"

#include <chrono>
#include <string>
#include <utility>
#include <vector>

namespace updraft::accounts
{

// Slows password and code guessing without giving anyone a way to lock an owner's known devices out:
//   - the address (an IPv6 /64): 20 tries, then one every 45 s, whatever names it tries; the /48 around it, which one
//     customer may hold whole: 60, then one every 15 s;
//   - the account, over all addresses: 30 tries, then one every 30 s. Once a crowd has used that up, an address that
//     has not tried this name lately still gets 3 of its own, so the owner at another address gets in; all such
//     newcomers together get 100 an hour, so a very large crowd can keep a new device waiting, though never a known
//     one;
//   - a device that signed in to this account before (it holds a random token) has 10 tries of its own that nobody else
//     can use up, also behind an address shared with the attacker.
// A try is taken before the work and given back when it succeeds, so parallel tries count too.
class UPDRAFT_ACCOUNTS_EXPORT SignInGuard
{
public:
    struct Who
    {
        std::string account;   // the name as typed (normalised), known or not: the answer must not tell them apart
        std::string network;   // http::Peer::network
        std::string device;    // the hash of a device token that belongs to the account, else ""
        std::string site = {}; // http::Peer::site
    };

    class UPDRAFT_ACCOUNTS_EXPORT Ticket
    {
    public:
        bool allowed = false;
        std::chrono::seconds wait{ 0 }; // when not

    private:
        friend class SignInGuard;
        std::vector<std::pair<std::string, RateLimiter::Rule>> m_taken;
    };

    explicit SignInGuard(RateLimiter::Clock clock = {})
        : m_limits(std::move(clock))
    {}

    Ticket password(const Who& who);
    Ticket code(const Who& who); // a six-digit code can be guessed: 10 tries, then one every 6 minutes
    void succeeded(const Ticket& t);

private:
    bool take(Ticket* t, const std::string& key,
              const RateLimiter::Rule& rule); // false: everything taken is given back
    RateLimiter m_limits;
};

} // namespace updraft::accounts
