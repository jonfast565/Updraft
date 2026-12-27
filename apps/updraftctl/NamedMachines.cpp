#include "NamedMachines.h"

#include "Fleet.h"
#include "Question.h"
#include "updraft/model/MachineName.h"
#include "updraft/model/ApproverLabel.h"

#include <algorithm>
#include <iostream>

using namespace updraft;

NamedMachines NamedMachines::read(const base::CommandLine& p, const SealedCommand::Server& server)
{
    NamedMachines n;
    std::string why;

    const auto listed = FleetCommand::call(server.url, FleetCommand::tokenFor(server.url, server.tokenFile), "GET",
                                           "/admin/machines", {}, &why);
    if (listed)
    {
        for (const base::Json& m : (*listed)["machines"].array())
        {
            n.m_names[m["id"].asString()] = MachineName::reported(m);
        }
    }

    auto enrolled = SealedCommand::enrolled(p, server, &why);
    n.m_known = enrolled.has_value();

    if (enrolled)
    {
        n.m_enrolled = std::move(*enrolled);
    }

    return n;
}

std::string NamedMachines::name(const std::string& id) const
{
    const auto it = m_names.find(id);
    return it == m_names.end() ? std::string() : it->second;
}

std::string NamedMachines::doubt(const std::string& id) const
{
    return doubtThat(id, name(id));
}

std::string NamedMachines::doubtThat(const std::string& id, const std::string& typed) const
{
    if (!m_known)
    {
        return "it can't be told here whether anybody vouched for this name";
    }

    const auto it = std::find_if(m_enrolled.begin(), m_enrolled.end(),
                                 [&](const auto& m)
                                 {
                                     return m.machine == id;
                                 });
    return it != m_enrolled.end() && it->believed() && it->called(typed)
               ? std::string()
               : "nobody vouched for this name: the fleet server says so";
}

void NamedMachines::show(const std::vector<std::string>& ids) const
{
    for (const std::string& id : ids)
    {
        const std::string called = name(id), why = doubt(id);
        std::cerr << "  " << ApproverLabel::revealed(id) << "  "
                  << (called.empty() ? "-" : ApproverLabel::revealed(called)) << (why.empty() ? "" : "  (" + why + ")")
                  << "\n";
    }
}

bool NamedMachines::meant(const base::CommandLine& p, const std::vector<std::string>& typed,
                          const std::vector<std::string>& ids)
{
    std::vector<std::pair<std::string, std::string>>
        named; // the start of an id that was typed says itself which machine it is

    for (std::size_t i = 0; i < typed.size() && i < ids.size(); ++i)
    {
        if (!ids[i].starts_with(typed[i]))
        {
            named.emplace_back(typed[i], ids[i]);
        }
    }

    if (named.empty())
    {
        return true;
    }

    const NamedMachines known = read(p, { p.value("server"), p.value("token-file") });
    bool sure = true;

    for (const auto& [name, id] : named)
    {
        if (const std::string why = known.doubtThat(id, name); !why.empty())
        {
            std::cerr << ApproverLabel::revealed(name) << " is " << ApproverLabel::revealed(id) << ": " << why << "\n";
            sure = false;
        }
    }

    return sure ||
           Question::yes("Approve it for " + std::string(named.size() == 1 ? "that machine" : "those machines") + "?");
}
