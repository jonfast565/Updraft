#include "updraft/machine_care/MacAccounts.h"

#include "updraft/base/Text.h"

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

namespace
{

constexpr const char* kDscl = "/usr/bin/dscl";
constexpr const char* kPolicy = "/usr/bin/pwpolicy";
constexpr const char* kMember = "/usr/bin/dsmemberutil";
constexpr const char* kGroupTool = "/usr/sbin/dseditgroup";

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

        AccountReport::Account account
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
        {
            // nobody signs in as root until it is given a password, and with it a way to prove it
            const auto how = m_exec(kDscl, { ".", "-read", "/Users/" + name, "AuthenticationAuthority" });

            account.admin = Is::Yes;
            account.enabled = how.output.find("No such key") != std::string::npos ? Is::No : Is::Unknown;
        }

        if (account.enabled == Is::Unknown)
        {
            account.enabled = enabledFrom(m_exec(kPolicy, { "-u", name, "authentication-allowed" }).output);
        }

        if (account.admin == Is::Unknown)
        {
            account.admin = adminFrom(m_exec(kMember, { "checkmembership", "-U", name, "-G", "admin" }).output);
        }

        out.add(std::move(account));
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

} // namespace updraft::agent
