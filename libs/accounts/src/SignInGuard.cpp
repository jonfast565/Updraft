#include "updraft/accounts/SignInGuard.h"

#include <algorithm>

namespace updraft::accounts
{

using namespace std::chrono_literals;

namespace
{

constexpr RateLimiter::Rule kAddress
{
    20,
    45s
};
constexpr RateLimiter::Rule kSite
{
    60,
    15s
};
constexpr RateLimiter::Rule kAccount
{
    30,
    30s
};
constexpr RateLimiter::Rule kNewcomer
{
    3,
    300s
};
constexpr RateLimiter::Rule kNewcomers
{
    100,
    36s
};
constexpr RateLimiter::Rule kDevice
{
    10,
    90s
};
constexpr RateLimiter::Rule kCode
{
    10,
    360s
};

}

bool SignInGuard::take(Ticket* t, const std::string& key, const RateLimiter::Rule& rule)
{
    if (m_limits.take(key, rule))
    {
        t->m_taken.emplace_back(key, rule);
        return true;
    }

    succeeded(*t);
    t->m_taken.clear();
    t->wait = std::max<std::chrono::seconds>(1s, m_limits.wait(key, rule));
    return false;
}

SignInGuard::Ticket SignInGuard::password(const Who& who)
{
    Ticket ticket;

    if (!who.device.empty() && take(&ticket, "device " + who.device, kDevice))
    {
        ticket.allowed = true;
        return ticket;
    }

    if (!take(&ticket, "address " + who.network, kAddress))
    {
        return ticket;
    }

    if (!who.site.empty() && who.site != who.network && !take(&ticket, "site " + who.site, kSite))
    {
        return ticket;
    }

    if (m_limits.take("account " + who.account, kAccount))
    {
        ticket.m_taken.emplace_back("account " + who.account, kAccount);
    }
    else if (!take(&ticket, "newcomer " + who.account + " " + who.network, kNewcomer) ||
             !take(&ticket, "newcomers " + who.account, kNewcomers))
    {
        return ticket;
    }

    ticket.allowed = true;
    ticket.wait = 0s;
    return ticket;
}

SignInGuard::Ticket SignInGuard::code(const Who& who)
{
    Ticket ticket;
    ticket.allowed = take(&ticket, who.device.empty() ? "code " + who.account : "device code " + who.device, kCode);

    return ticket;
}

void SignInGuard::succeeded(const Ticket& t)
{
    for (const auto& [key, rule] : t.m_taken)
    {
        m_limits.giveBack(key, rule);
    }
}

} // namespace updraft::accounts
