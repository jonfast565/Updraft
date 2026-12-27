#include "updraft/rollout/Plan.h"

#include "Check.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Text.h"
#include "updraft/rollout/ApprovedRing.h"
#include "updraft/rollout/Send.h"

#include <algorithm>
#include <cctype>

namespace updraft::rollout
{

using base::Text;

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

    const fleet::Command& otherCommand = command->command;

    if (otherCommand.action == fleet::CommandAction::RunScript)
    {
        return "Run a " + otherCommand.script.interpreter + " script";
    }

    return fleet::Packages::describe(otherCommand.packages);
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

int Plan::ringOf(const std::string& commandId, const std::string& machine) const
{
    const auto isIt = [&](const Send& send)
    {
        return send.command == commandId && std::ranges::find(send.machines, machine) != send.machines.end();
    };

    for (std::size_t i = 0; i < approvedRings.size(); ++i)
    {
        if (std::ranges::any_of(approvedRings[i].sends, isIt))
        {
            return int(i);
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
