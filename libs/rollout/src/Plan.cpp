#include "updraft/rollout/Plan.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"
#include "updraft/base/Version.h"

#include <algorithm>
#include <cctype>
#include <set>

namespace updraft::rollout
{

using base::Text;

namespace
{

// The plan's own rules, one small check each; "" when it holds.
class Check
{
public:
    static bool name(std::string_view s, std::size_t max)
    {
        const auto ok = [](char c)
        {
            return std::isalnum(static_cast<unsigned char>(c)) || c == '.' || c == '_' || c == '-' || c == '+';
        };

        return !s.empty() && s.size() <= max && std::all_of(s.begin(), s.end(), ok);
    }

    static std::string change(const Plan& p)
    {
        if (p.version.has_value() == p.command.has_value())
        {
            return "a plan changes one thing: a version or a command";
        }

        return p.version ? version(*p.version) : command(*p.command);
    }

    // One ring among the others: what the earlier ones already took is what it is measured against.
    static std::string ringAt(const std::vector<Ring>& rings, std::size_t at)
    {
        int widest = 0;
        std::set<std::string> groups;

        for (std::size_t i = 0; i < at; ++i)
        {
            (void)ring(rings[i], &widest, &groups);
        }

        const std::string why = ring(rings[at], &widest, &groups);
        return why.empty() && widest == 100 && at + 1 < rings.size() ? "everyone can only be the last ring" : why;
    }

    static std::string rings(const Plan& p)
    {
        if (p.rings.empty() || p.rings.size() > std::size_t(Plan::kMaxRings))
        {
            return "a plan needs 1 to 10 rings";
        }

        for (std::size_t i = 0; i < p.rings.size(); ++i)
        {
            if (const std::string why = ringAt(p.rings, i); !why.empty())
            {
                return "ring " + std::to_string(i + 1) + ": " + why;
            }
        }

        // pins for host groups are taken out by the last ring, so it has to reach everyone
        if (p.version && p.percentThrough(int(p.rings.size()) - 1) != 100)
        {
            return "the last ring of a version rollout must be everyone (100%)";
        }

        return {};
    }

private:
    static std::string version(const VersionChange& v)
    {
        if (!name(v.product, 100))
        {
            return "the product name is missing or not a plain name";
        }

        if (!name(v.channel, 40))
        {
            return "the channel is missing or not a plain name";
        }

        const auto parsed = base::Version::parse(v.version);
        if (!parsed || parsed->toString() != v.version)
        {
            return "the version must be written like 2.1.0";
        }

        if (!base::Fs::isAbsolute(v.policyFile))
        {
            return "the policy file needs a full path";
        }

        return {};
    }

    static std::string command(const CommandChange& c)
    {
        if (!CommandChange::allowed(c.command.action))
        {
            return "a staged command must be run-script or packages (stage a product version through the policy instead)";
        }

        if (c.validForMinutes < 1 || c.validForMinutes > 30 * 24 * 60)
        {
            return "a command must be valid for between a minute and 30 days";
        }

        return {};
    }

    static std::string ring(const Ring& r, int* widest, std::set<std::string>* groups)
    {
        const bool byGroup = !r.target.groups.empty();

        if (byGroup == (r.target.percent != 0))
        {
            return "name a percentage or host groups, not both";
        }

        if (!byGroup && (r.target.percent < 1 || r.target.percent > 100))
        {
            return "the percentage must be 1 to 100";
        }

        if (!byGroup && r.target.percent <= *widest)
        {
            return "each percentage must be larger than the one before";
        }

        if (!byGroup)
        {
            *widest = r.target.percent;
        }

        if (r.target.groups.size() > 20)
        {
            return "at most 20 host groups";
        }

        for (const std::string& g : r.target.groups)
        {
            if (!name(g, 40))
            {
                return "'" + g + "' is not a host group name";
            }

            if (!groups->insert(g).second)
            {
                return "host group " + g + " is named twice";
            }
        }

        if (r.soakMinutes < 0 || r.soakMinutes > Plan::kMaxSoakMinutes)
        {
            return "the soak time must be at most 30 days";
        }

        if (r.guard.maxFailurePercent < 0 || r.guard.maxFailurePercent > 99)
        {
            return "the highest failure rate must be 0 to 99%";
        }

        if (r.guard.minResults < 1 || r.guard.minResults > 100000)
        {
            return "the smallest number of results must be 1 to 100000";
        }

        return {};
    }
};

} // namespace

std::string RingTarget::text() const
{
    if (!groups.empty())
    {
        return (groups.size() == 1 ? "Group: " : "Groups: ") + Text::join(groups, ", ");
    }

    return everyone() ? "Everyone" : std::to_string(percent) + "%";
}

std::string Plan::newId()
{
    return "rollout-" + base::Crypto::toHex(base::Crypto::randomBytes(8));
}

std::string Plan::canonicalServer(std::string url)
{
    url = Text::trimmed(url);

    while (!url.empty() && url.back() == '/')
    {
        url.pop_back();
    }

    return url;
}

std::string Plan::change() const
{
    if (version)
    {
        return version->product + " " + version->version + " (" + version->channel + ")";
    }

    if (!command)
    {
        return {};
    }

    const fleet::Command& c = command->command;

    if (c.action == fleet::CommandAction::RunScript)
    {
        return "Run a " + c.script.interpreter + " script";
    }

    return fleet::Packages::describe(c.packages);
}

std::string Plan::ringName(int i) const
{
    return "Ring " + std::to_string(i + 1) +
           (i >= 0 && i < int(rings.size()) ? " (" + rings[std::size_t(i)].target.text() + ")" : "");
}

std::vector<std::string> Plan::groupsThrough(int ring) const
{
    std::vector<std::string> out;

    for (int i = 0; i <= ring && i < int(rings.size()); ++i)
    {
        out.insert(out.end(), rings[std::size_t(i)].target.groups.begin(), rings[std::size_t(i)].target.groups.end());
    }

    return out;
}

int Plan::percentThrough(int ring) const
{
    int widest = 0;

    for (int i = 0; i <= ring && i < int(rings.size()); ++i)
    {
        widest = std::max(widest, rings[std::size_t(i)].target.percent);
    }

    return widest;
}

std::vector<std::string> Plan::addressed() const
{
    std::vector<std::string> out;

    for (const ApprovedRing& r : approvedRings)
    {
        for (const Send& s : r.sends)
        {
            out.insert(out.end(), s.machines.begin(), s.machines.end());
        }
    }

    return out;
}

int Plan::ringOf(const std::string& id, const std::string& machine) const
{
    for (std::size_t i = 0; i < approvedRings.size(); ++i)
    {
        for (const Send& s : approvedRings[i].sends)
        {
            if (s.command == id && std::find(s.machines.begin(), s.machines.end(), machine) != s.machines.end())
            {
                return int(i);
            }
        }
    }

    return -1;
}

std::vector<std::string> Plan::commandIds() const
{
    std::vector<std::string> out;

    for (const ApprovedRing& r : approvedRings)
    {
        for (const Send& s : r.sends)
        {
            out.push_back(s.command);
        }
    }

    return out;
}

void Plan::confirm(const std::string& id)
{
    for (ApprovedRing& r : approvedRings)
    {
        for (Send& s : r.sends)
        {
            s.confirmed = s.confirmed || s.command == id;
        }
    }
}

void Plan::note(base::TimePoint at, std::string text)
{
    events.push_back({ at, std::move(text) });

    if (events.size() > std::size_t(kMaxEvents))
    {
        events.erase(events.begin());
    }
}

std::string Plan::ringProblem(int ring) const
{
    return ring >= 0 && ring < int(rings.size()) ? Check::ringAt(rings, std::size_t(ring)) : std::string();
}

std::string Plan::problem() const
{
    if (name.empty() || Text::utf16Length(name) > 100 || name.find('\n') != std::string::npos)
    {
        return "a plan needs a name of at most 100 characters";
    }

    if (const std::string why = Check::change(*this); !why.empty())
    {
        return why;
    }

    return Check::rings(*this);
}

} // namespace updraft::rollout
