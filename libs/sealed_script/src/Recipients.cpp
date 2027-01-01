#include "updraft/sealed_script/Recipients.h"

#include "updraft/base/Text.h"
#include "updraft/model/MachineName.h"

#include <algorithm>

namespace updraft::sealed_script
{

using base::Json;
using certs::EnrolledMachine;

bool Recipients::has(const std::vector<std::string>& list, const std::string& x)
{
    return std::ranges::find(list, x) != list.end();
}

bool Recipients::targeted(const fleet::CommandTarget& t, const Json& m)
{
    if (t.all || has(t.machines, m["id"].asString()))
    {
        return true;
    }

    const auto& groups = m["host_groups"].array();

    const auto matches = [&](const Json& g)
    {
        return has(t.groups, g.asString());
    };

    return std::ranges::any_of(groups, matches);
}

std::string Recipients::nameOf(const Json& m)
{
    const std::string name = MachineName::reported(m);

    return name.empty() ? MachineName::unnamed(m["id"].asString()) : name;
}

// What the server lists, and the machines that joined but have reported nothing yet.
std::vector<Json> Recipients::everyone(const Json& listed, const std::vector<EnrolledMachine>& enrolled)
{
    std::vector<Json> all(listed.array().begin(), listed.array().end());

    for (const EnrolledMachine& e : enrolled)
    {
        const auto matches = [&](const Json& m)
        {
            return m["id"].asString() == e.machine;
        };

        const bool known = std::any_of(listed.array().begin(), listed.array().end(), matches);
        if (!known && e.access == "open")
        {
            all.push_back(Json().set("id", e.machine));
        }
    }

    return all;
}

Recipients Recipients::of(const Json& machines, const fleet::CommandTarget& target,
                          const std::vector<EnrolledMachine>& enrolled)
{
    Recipients recipients;
    std::vector<std::string> missing = target.machines;

    for (const Json& m : everyone(machines, enrolled))
    {
        if (!targeted(target, m))
        {
            continue;
        }

        const std::string& id = m["id"].asString();

        std::erase(missing, id);

        const auto hasMachine = [&](const EnrolledMachine& e)
        {
            return e.machine == id;
        };

        const auto it = std::ranges::find_if(enrolled, hasMachine);
        if (it == enrolled.end() || it->access != "open")
        {
            recipients.out.push_back(nameOf(m));
        }
        else if (it->standing == EnrolledMachine::Standing::Broken)
        {
            recipients.broken.push_back(nameOf(m));
        }
        else if (!it->believed())
        {
            recipients.open.push_back(nameOf(m));
        }
        else if (has(target.machines, id) && !target.all && !it->called(MachineName::reported(m)))
        {
            recipients.renamed.push_back(nameOf(m));
        }
        else
        {
            recipients.ready.push_back({ id, nameOf(m), it->key });
        }
    }

    for (const std::string& id : missing)
    {
        recipients.out.push_back(MachineName::unnamed(id)); // the server does not list it
    }

    return recipients;
}

std::string Recipients::someOf(const std::vector<std::string>& names)
{
    const std::vector<std::string> shown(names.begin(),
                                         names.begin() + std::ptrdiff_t(std::min<std::size_t>(names.size(), 5)));

    return base::Text::join(shown, ", ") + (names.size() > shown.size()
                                                ? " and " + std::to_string(names.size() - shown.size()) + " more"
                                                : std::string());
}

std::string Recipients::problem(bool leaveOut) const
{
    if (!leaveOut)
    {
        if (!broken.empty())
        {
            return "Not the key that was vouched for: " + someOf(broken) + ".";
        }

        if (!open.empty())
        {
            return "Nobody has vouched for: " + someOf(open) + ".";
        }

        if (!renamed.empty())
        {
            return "Nobody has vouched for the name of: " + someOf(renamed) + ".";
        }

        if (!out.empty())
        {
            return "Not in the fleet: " + someOf(out) + ".";
        }
    }

    if (ready.empty())
    {
        return "No machine that can be sent something encrypted.";
    }

    if (ready.size() > ScriptSealer::kMaxMachines)
    {
        return "This can go to at most " + std::to_string(ScriptSealer::kMaxMachines) + " machines at once.";
    }

    return {};
}

std::vector<ScriptSealer::Machine> Recipients::keys() const
{
    std::vector<ScriptSealer::Machine> all;

    for (const Machine& m : ready)
    {
        all.push_back({ m.id, m.key });
    }

    return all;
}

} // namespace updraft::sealed_script
