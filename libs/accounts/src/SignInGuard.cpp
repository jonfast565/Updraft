#include "updraft/accounts/SignInGuard.h"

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
    Ticket t;

    if (!who.device.empty() && take(&t, "device " + who.device, kDevice))
    {
        t.allowed = true;
        return t;
    }

    if (!take(&t, "address " + who.network, kAddress))
    {
        return t;
    }

    if (!who.site.empty() && who.site != who.network && !take(&t, "site " + who.site, kSite))
    {
        return t;
    }

    if (m_limits.take("account " + who.account, kAccount))
    {
        t.m_taken.emplace_back("account " + who.account, kAccount);
    }
    else if (!take(&t, "newcomer " + who.account + " " + who.network, kNewcomer) ||
             !take(&t, "newcomers " + who.account, kNewcomers))
    {
        return t;
    }

    t.allowed = true;
    t.wait = 0s;
    return t;
}

SignInGuard::Ticket SignInGuard::code(const Who& who)
{
    Ticket t;
    t.allowed = take(&t, who.device.empty() ? "code " + who.account : "device code " + who.device, kCode);
    return t;
}

void SignInGuard::succeeded(const Ticket& t)
{
    for (const auto& [key, rule] : t.m_taken)
    {
        m_limits.giveBack(key, rule);
    }
}

} // namespace updraft::accounts
