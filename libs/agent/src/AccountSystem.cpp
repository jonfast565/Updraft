#include "updraft/agent/AccountSystem.h"

#include "updraft/base/Text.h"

#include <algorithm>

#ifndef _WIN32
#include <unistd.h>
#endif
#ifdef __APPLE__
#include <utmpx.h>
#endif

namespace updraft::agent
{

using Is = AccountReport::Is;
using Op = fleet::AccountChange::Op;
using Fixed = AccountReport::Fixed;

AccountSystem::Outcome AccountSystem::carryOut(AccountSystem& system, const Change& c)
{
    const AccountReport before = system.read();

    if (const std::string why = c.refusal(before); !why.empty())
    {
        return { why == "failed" ? "failed" : "refused", why };
    }

    if (c.done(before))
    {
        return { "applied", "unchanged" };
    }

    if (const std::string why = system.apply(c); !why.empty())
    {
        return { why == "sudo-rules" || why == "no-admin-group" ? "refused" : "failed", why };
    }

    return c.done(system.read()) ? Outcome{ "applied", {} } : Outcome{ "failed", "not-changed" };
}

AccountSystem::Outcome AccountSystem::endTerm(AccountSystem& system, const std::string& name, bool alone)
{
    const AccountReport before = system.read();

    if (!before.reason.empty())
    {
        return { "failed", before.reason };
    }

    const auto* a = before.find(name);

    if (!a)
    {
        return before.whole ? Outcome{ "applied", "no-account" } : Outcome{ "failed", "no-account" };
    }

    if (a->fixed != Fixed::No)
    {
        return { "refused", a->fixed == Fixed::Own ? "own-account" : "system-account" };
    }

    if (a->admin == Is::No)
    {
        return { "applied", "unchanged" };
    }

    const bool another = std::any_of(before.accounts.begin(), before.accounts.end(),
                                     [a](const auto& o)
                                     {
                                         return &o != a && o.enabled == Is::Yes && o.admin == Is::Yes;
                                     });
    if (!another && !alone)
    {
        return { "refused", "last-admin" };
    }

    const std::string why = system.takeBack(name);
    const AccountReport after = system.read();
    const auto* now = after.find(name);

    if (now && now->admin == Is::No)
    {
        return { "applied", {} };
    }

    return { "failed", why.empty() ? now && now->admin == Is::Unknown ? "admin-unknown" : "not-changed" : why };
}

std::string AccountSystem::toolProblem(const base::Process::Outcome& o)
{
    if (!o.started)
    {
        return "no-tool";
    }

    if (o.cancelled)
    {
        return "interrupted";
    }

    if (o.timedOut)
    {
        return "timeout";
    }

    if (o.exitCode == 0 && !o.crashed)
    {
        return {};
    }

    const std::string said = base::Text::lower(o.output);
    return base::Text::contains(said, "permission denied") || base::Text::contains(said, "not permitted") ? "permission"
                                                                                                          : "failed";
}

// ---- macOS -----------------------------------------------------------------------------------------------------------

namespace
{

constexpr const char *kDscl = "/usr/bin/dscl", *kPolicy = "/usr/bin/pwpolicy", *kMember = "/usr/bin/dsmemberutil",
                     *kGroupTool = "/usr/sbin/dseditgroup";

}

Is MacAccounts::enabledFrom(std::string_view said)
{
    // a password that has to be changed first is no lock
    if (said.find("allows user <") != std::string_view::npos ||
        said.find("until password is changed") != std::string_view::npos)
    {
        return Is::Yes;
    }

    return said.find("not allowed to authenticate") != std::string_view::npos ? Is::No : Is::Unknown;
}

Is MacAccounts::adminFrom(std::string_view said)
{
    if (said.find("user is not a member") != std::string_view::npos)
    {
        return Is::No;
    }

    return said.find("user is a member") != std::string_view::npos ? Is::Yes : Is::Unknown;
}

AccountReport MacAccounts::read()
{
    AccountReport out;
    const auto list = m_exec(kDscl, { ".", "-list", "/Users", "UniqueID" });

    if (const std::string why = toolProblem(list); !why.empty())
    {
        out.reason = why == "permission" ? why : "failed";
        return out;
    }

    for (const std::string& line : base::Text::split(list.output, '\n'))
    {
        const auto cut = line.find_last_of(" \t");

        if (cut == std::string::npos)
        {
            continue;
        }

        const std::string name = base::Text::trimmed(line.substr(0, cut));
        std::int64_t uid = 0;

        if (name.empty() || name.front() == '_' || name == "daemon" || name == "nobody" ||
            !base::Text::toInt64(line.substr(cut + 1), &uid))
        {
            continue; // services
        }

        AccountReport::Account a
        {
            name,
            Is::Unknown,
            Is::Unknown,
            m_last ? m_last(name) : std::string(),
            uid == 0                     ? Fixed::System
            : uid == std::int64_t(m_own) ? Fixed::Own
                                         : Fixed::No
        };

        if (!AccountReport::validName(name))
        {
            out.whole = false;
            continue;
        }

        if (uid == 0)
        { // nobody signs in as root until it is given a password, and with it a way to prove it
            const auto how = m_exec(kDscl, { ".", "-read", "/Users/" + name, "AuthenticationAuthority" });
            a.admin = Is::Yes;
            a.enabled = how.output.find("No such key") != std::string::npos ? Is::No : Is::Unknown;
        }

        if (a.enabled == Is::Unknown)
        {
            a.enabled = enabledFrom(m_exec(kPolicy, { "-u", name, "authentication-allowed" }).output);
        }

        if (a.admin == Is::Unknown)
        {
            a.admin = adminFrom(m_exec(kMember, { "checkmembership", "-U", name, "-G", "admin" }).output);
        }

        out.add(std::move(a));
    }

    return out;
}

std::string MacAccounts::apply(const Change& c)
{
    if (c.op == Op::Lock || c.op == Op::Unlock)
    {
        return toolProblem(m_exec(kPolicy, { "-u", c.name, c.op == Op::Lock ? "disableuser" : "enableuser" }));
    }

    return toolProblem(
        m_exec(kGroupTool, { "-o", "edit", c.op == Op::Admin ? "-a" : "-d", c.name, "-t", "user", "admin" }));
}

// ---- this computer ---------------------------------------------------------------------------------------------------

#ifndef _WIN32
namespace
{

class NoAccounts : public AccountSystem
{ // Haiku has one user, and others have tools of their own
public:
    AccountReport read() override
    {
        AccountReport r;
        r.reason = "unsupported";
        return r;
    }

    std::string apply(const Change&) override { return "unsupported"; }
};

} // namespace

std::unique_ptr<AccountSystem> AccountSystem::host(const Cancelled& cancelled)
{
#if defined(__linux__)
    return std::make_unique<LinuxAccounts>("", PostureCollector::processExec(cancelled), unsigned(geteuid()));
#elif defined(__APPLE__)
    return std::make_unique<MacAccounts>(
        PostureCollector::processExec(cancelled),
        [](const std::string& name)
        {
            lastlogx found{};
            const bool any = getlastlogxbyname(name.c_str(), &found) && found.ll_tv.tv_sec > 0;
            return any ? base::Time::toIso(base::TimePoint(std::chrono::seconds(found.ll_tv.tv_sec))) : std::string();
        },
        unsigned(geteuid()));
#else
    (void)cancelled;
    return std::make_unique<NoAccounts>();
#endif
}
#endif

} // namespace updraft::agent
