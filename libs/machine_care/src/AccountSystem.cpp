#include "updraft/machine_care/AccountSystem.h"

#include "NoAccounts.h"
#include "updraft/base/Text.h"
#include "updraft/machine_care/LinuxAccounts.h"
#include "updraft/machine_care/MacAccounts.h"

#include <algorithm>

#ifndef _WIN32
#include <unistd.h>
#endif
#ifdef __APPLE__
#include <utmpx.h>
#endif

namespace updraft::agent
{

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

    const auto* found = before.find(name);

    if (!found)
    {
        return before.whole ? Outcome{ "applied", "no-account" } : Outcome{ "failed", "no-account" };
    }

    if (found->fixed != Fixed::No)
    {
        return { "refused", found->fixed == Fixed::Own ? "own-account" : "system-account" };
    }

    if (found->admin == Is::No)
    {
        return { "applied", "unchanged" };
    }

    auto matches = [found](const auto& o)
    {
        return &o != found && o.enabled == Is::Yes && o.admin == Is::Yes;
    };

    const bool another = std::ranges::any_of(before.accounts, std::move(matches));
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

#ifndef _WIN32
std::unique_ptr<AccountSystem> AccountSystem::host(const Cancelled& cancelled)
{
#if defined(__linux__)
    return std::make_unique<LinuxAccounts>("", PostureCollector::processExec(cancelled), unsigned(geteuid()));
#elif defined(__APPLE__)
    const auto lastLogin = [](const std::string& name)
    {
        lastlogx found{};
        const bool any = getlastlogxbyname(name.c_str(), &found) && found.ll_tv.tv_sec > 0;

        return any ? base::Time::toIso(base::TimePoint(std::chrono::seconds(found.ll_tv.tv_sec))) : std::string();
    };

    return std::make_unique<MacAccounts>(PostureCollector::processExec(cancelled), lastLogin, unsigned(geteuid()));
#else
    (void)cancelled;
    return std::make_unique<NoAccounts>();
#endif
}

#endif

} // namespace updraft::agent
