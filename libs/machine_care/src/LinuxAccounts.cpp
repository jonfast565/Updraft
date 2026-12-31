#include "updraft/machine_care/LinuxAccounts.h"

#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"

#include <algorithm>
#include <chrono>
#include <fstream>
#include <set>

#ifdef __linux__
#include <utmp.h>
#endif

namespace updraft::agent
{

using base::Fs;
using base::Text;
using Is = AccountReport::Is;
using Op = fleet::AccountChange::Op;
using Fixed = AccountReport::Fixed;

namespace
{

constexpr std::size_t kMostText = 4 * 1024 * 1024;
constexpr const char* kUserTool = "/usr/sbin/usermod";
constexpr const char* kGroupTool = "/usr/bin/gpasswd";
constexpr std::int64_t kNobody = 65534;

} // namespace

std::vector<std::vector<std::string>> LinuxAccounts::table(const std::string& path, std::size_t columns)
{
    std::vector<std::vector<std::string>> out;

    for (const std::string& line : Text::split(Fs::readFile(path, kMostText).value_or(""), '\n'))
    {
        if (auto parts = Text::split(line, ':'); parts.size() >= columns)
        {
            out.push_back(std::move(parts));
        }
    }

    return out;
}

// The groups that administer by custom: su and the desktop's own questions (polkit) ask for them, whatever sudo says.
bool LinuxAccounts::customary(const std::string& group)
{
    return group == "sudo" || group == "wheel" || group == "admin";
}

std::vector<LinuxAccounts::User> LinuxAccounts::users() const
{
    std::vector<User> out;

    for (const auto& f : table(m_root + "/etc/passwd", 7))
    {
        std::int64_t uid = 0;
        std::int64_t gid = 0;
        if (Text::toInt64(f[2], &uid) && Text::toInt64(f[3], &gid) && uid >= 0 && gid >= 0)
        {
            out.push_back({ f[0], f[1], f[5], f[6], unsigned(uid), unsigned(gid) });
        }
    }

    return out;
}

std::vector<LinuxAccounts::Group> LinuxAccounts::groups() const
{
    std::vector<Group> out;

    for (const auto& f : table(m_root + "/etc/group", 4))
    {
        std::int64_t gid = 0;
        if (Text::toInt64(f[2], &gid) && gid >= 0)
        {
            out.push_back({ f[0], unsigned(gid), Text::split(Text::trimmed(f[3]), ',') });
        }
    }

    return out;
}

std::vector<LinuxAccounts::Group> LinuxAccounts::groupsOf(const User& u) const
{
    std::vector<Group> out = groups();

    const auto matches = [&u](const Group& g)
    {
        return g.gid != u.gid && std::ranges::find(g.members, u.name) == g.members.end();
    };

    std::erase_if(out, matches);
    return out;
}

// A locked password alone locks nobody out: SSH keys go on working. An account that has run out does.
Is LinuxAccounts::enabled(const User& user) const
{
    static const std::set<std::string, std::less<>> kNoShell{ "nologin", "false", "sync", "halt", "shutdown" };
    if (kNoShell.contains(user.shell.substr(user.shell.rfind('/') + 1)))
    {
        return Is::No;
    }

    if (user.password != "x")
    {
        return user.password.starts_with('*') || user.password.starts_with('!') ? Is::Unknown : Is::Yes;
    }

    if (!Fs::readFile(m_root + "/etc/shadow", kMostText))
    {
        return Is::Unknown;
    }

    for (const auto& fields : table(m_root + "/etc/shadow", 8))
    {
        if (fields[0] != user.name)
        {
            continue;
        }

        std::int64_t ends = 0;
        const auto today = std::chrono::duration_cast<std::chrono::hours>(m_now.time_since_epoch()).count() / 24;
        if (Text::toInt64(fields[7], &ends) && ends >= 0 && today >= ends)
        {
            return Is::No;
        }

        if (!fields[1].starts_with('!') && !fields[1].starts_with('*'))
        {
            return Is::Yes;
        }

        return hasKeys(user) ? Is::Yes : Is::No;
    }

    return Is::Unknown;
}

bool LinuxAccounts::hasKeys(const User& user) const
{
    for (const char* keys : { "/.ssh/authorized_keys", "/.ssh/authorized_keys2" })
    {
        if (!Text::trimmed(Fs::readRegular(m_root + user.home + keys, kMostText).value_or("")).empty())
        {
            return true;
        }
    }

    return false;
}

Is LinuxAccounts::admin(const User& u, const SudoRules& rules) const
{
    using May = SudoRules::May;

    if (u.uid == 0)
    {
        return Is::Yes;
    }

    const May own = rules.user(u.name);
    bool full = own == May::Yes;
    bool unclear = own == May::Unclear || rules.allUnclear();

    for (const Group& g : groupsOf(u))
    {
        const May may = rules.group(g.name);

        full = full || may == May::Yes;
        unclear = unclear || may == May::Unclear || (may == May::No && customary(g.name));
    }

    return full && own != May::Unclear ? Is::Yes : full || unclear ? Is::Unknown : Is::No;
}

// Newer systems keep it in a database instead, and what is left of the old file tells nothing.
std::string LinuxAccounts::last(unsigned uid) const
{
#ifdef __linux__
    if (Fs::existsAny(m_root + "/var/lib/lastlog/lastlog2.db"))
    {
        return {};
    }

    std::ifstream file(m_root + "/var/log/lastlog", std::ios::binary);

    if (!file)
    {
        return {};
    }

    struct lastlog one{};

    file.seekg(std::streamoff(uid) * std::streamoff(sizeof one));

    if (!file.read(reinterpret_cast<char*>(&one), sizeof one) || one.ll_time <= 0)
    {
        return "never";
    }

    return base::Time::toIso(base::TimePoint(std::chrono::seconds(one.ll_time)));
#else
    (void)uid;
    return {};
#endif
}

AccountReport LinuxAccounts::read()
{
    AccountReport out;
    const std::vector<User> all = users();

    if (all.empty())
    {
        out.reason = "failed";
        return out;
    }

    std::int64_t first = 1000;

    for (const std::string& line : Text::split(Fs::readFile(m_root + "/etc/login.defs", kMostText).value_or(""), '\n'))
    {
        if (!line.starts_with("UID_MIN"))
        {
            continue;
        }

        std::int64_t n = 0;
        if (Text::toInt64(Text::trimmed(line.substr(7)), &n) && n > 0)
        {
            first = n;
        }
    }

    const SudoRules rules = SudoRules::load(m_root);
    for (const User& u : all)
    {
        const Is may = admin(u, rules);
        const bool person = u.uid == 0 || (std::int64_t(u.uid) >= first && std::int64_t(u.uid) != kNobody);
        const Is can = person || may == Is::Yes ? enabled(u) : Is::No;

        if (!person && can == Is::No)
        {
            continue; // a service
        }

        out.add(
        {
            u.name, can, may, last(u.uid),
            u.uid == 0       ? Fixed::System
            : u.uid == m_own ? Fixed::Own
                             : Fixed::No
        });
    }

    return out;
}

std::string LinuxAccounts::run(const std::string& tool, const std::vector<std::string>& args) const
{
    return toolProblem(m_exec(tool, args));
}

std::string LinuxAccounts::apply(const Change& c)
{
    if (c.op == Op::Admin)
    {
        return makeAdmin(c.name);
    }

    if (c.op == Op::NoAdmin)
    {
        return takeAdmin(c.name);
    }

    // The first day of 1970 is not used for it: some programs read that as "never".
    if (c.op == Op::Lock)
    {
        return run(kUserTool, { "-L", "-e", "1", c.name });
    }

    if (const std::string why = run(kUserTool, { "-e", "", c.name }); !why.empty())
    {
        return why;
    }

    run(kUserTool, { "-U", c.name }); // refuses for an account that never had a password, which is right
    return {};
}

std::string LinuxAccounts::makeAdmin(const std::string& name) const
{
    const SudoRules rules = SudoRules::load(m_root);
    for (const Group& g : groups())
    {
        if (rules.group(g.name) == SudoRules::May::Yes)
        {
            return run(kUserTool, { "-a", "-G", g.name, name });
        }
    }

    return "no-admin-group";
}

// Out of every group that gives the right. A rule of sudo's own for this account is its owner's to change.
std::string LinuxAccounts::takeAdmin(const std::string& name) const
{
    const SudoRules rules = SudoRules::load(m_root);
    const auto all = users();

    const auto hasName = [&name](const User& x)
    {
        return x.name == name;
    };

    const auto found = std::ranges::find_if(all, hasName);

    if (found == all.end())
    {
        return "no-account";
    }

    std::vector<std::string> from;

    for (const Group& g : groupsOf(*found))
    {
        if (rules.group(g.name) != SudoRules::May::Yes && !customary(g.name))
        {
            continue;
        }

        if (g.gid == found->gid)
        {
            return "sudo-rules"; // its own group: that is no membership to end
        }

        from.push_back(g.name);
    }

    if (rules.user(name) != SudoRules::May::No || rules.allUnclear() || from.empty())
    {
        return "sudo-rules";
    }

    for (const std::string& g : from)
    {
        if (const std::string why = run(kGroupTool, { "-d", name, g }); !why.empty())
        {
            return why;
        }
    }

    return {};
}

// It was in none of these groups when the rights were given. A rule its owner wrote into sudoers meanwhile is seen, not
// removed.
std::string LinuxAccounts::takeBack(const std::string& name)
{
    const SudoRules rules = SudoRules::load(m_root);
    const auto all = users();

    const auto hasName = [&name](const User& x)
    {
        return x.name == name;
    };

    const auto found = std::ranges::find_if(all, hasName);

    if (found == all.end())
    {
        return "no-account";
    }

    std::string why;

    for (const Group& g : groupsOf(*found))
    {
        if (rules.group(g.name) != SudoRules::May::Yes && !customary(g.name))
        {
            continue;
        }

        const std::string bad = g.gid == found->gid ? "sudo-rules" : run(kGroupTool, { "-d", name, g.name });
        if (why.empty())
        {
            why = bad;
        }
    }

    return !why.empty() ? why : rules.user(name) != SudoRules::May::No || rules.allUnclear() ? "sudo-rules" : "";
}

} // namespace updraft::agent
