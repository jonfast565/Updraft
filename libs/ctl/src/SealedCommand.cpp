#include "SealedCommand.h"

#include "fleet/FleetApi.h"
#include "MachinesCommand.h"
#include "Question.h"
#include "TrustOption.h"
#include "updraft/keys/ApprovalKey.h"
#include "updraft/keys/MachineDesk.h"
#include "updraft/model/ApproverLabel.h"
#include "updraft/sealed_script/Recipients.h"

#include <algorithm>
#include <iostream>

using namespace updraft;
using sealed_script::PageReader;
using sealed_script::Recipients;
using sealed_script::ScriptSealer;

std::optional<SealedCommand::Enrolled> SealedCommand::enrolled(const base::CommandLine& p, const std::string& server,
                                                               std::string* why)
{
    const auto fleet = TrustOption::fleet(p, TrustOption::fromServer(server), why);
    const auto ring = fleet ? MachinesCommand::ringFor(p, why) : nullptr;
    const auto list = ring ? FleetApi::callRaw(server, FleetApi::tokenFor(server), "GET", "/admin/enrollment", {}, why)
                           : std::nullopt;

    return list ? std::optional(keys::MachineDesk(*ring, *fleet).read(*list)) : std::nullopt;
}

std::shared_ptr<SealedCommand> SealedCommand::prepare(const base::CommandLine& p, const std::string& server,
                                                      std::string* why)
{
    auto command = std::make_shared<SealedCommand>();
    auto joined = enrolled(p, server, why);
    const auto machines =
        joined ? FleetApi::call(server, FleetApi::tokenFor(server), "GET", "/admin/machines", {}, why) : std::nullopt;

    if (!machines)
    {
        return nullptr;
    }

    command->m_machines = (*machines)["machines"];
    command->m_enrolled = std::move(*joined);
    return command;
}

fleet::BuiltCommand SealedCommand::seal(fleet::BuiltCommand built, const std::string& secretKey, const Trust& trust,
                                        bool leaveOut) const
{
    if (!built.command)
    {
        return built;
    }

    const fleet::Command& command = *built.command;
    const Recipients to =
        Recipients::of(m_machines, { command.allMachines, command.hostGroups, command.machines }, m_enrolled);
    std::string why = to.problem(leaveOut);

    if (!why.empty() && !leaveOut && !to.ready.empty() && to.left() > 0)
    {
        why += " Vouch for it (updraftctl fleet vouch), or send it without " +
               std::string(to.left() == 1 ? "that one" : "those") + ": --leave-out";
    }

    if (!why.empty())
    {
        return { std::nullopt, why };
    }

    for (const auto* left : { &to.open, &to.out, &to.broken, &to.renamed })
    {
        for (const std::string& name : *left)
        {
            std::cerr << "left out: " << name << "\n";
        }
    }

    return ScriptSealer::seal(command, to.keys(),
                              command.needsTwo ? ScriptSealer::approvers(trust, base::Time::now(), command.action)
                                               : std::vector<std::string>(),
                              secretKey);
}

bool SealedCommand::agreed(const fleet::CommandTarget& target, bool leaveOut) const
{
    if (!target.all && target.groups.empty())
    {
        return true;
    }

    const Recipients to = Recipients::of(m_machines, target, m_enrolled);

    if (!to.problem(leaveOut).empty())
    {
        return true; // seal() refuses, and says why
    }

    std::cerr << "It goes to:\n";

    for (const auto& m : to.ready)
    {
        std::cerr << "  " << ApproverLabel::revealed(m.id) << "  " << ApproverLabel::revealed(m.name) << "\n";
    }

    return Question::yes(
        "Approve it for " +
        std::string(to.ready.size() == 1 ? "this machine" : "these " + std::to_string(to.ready.size()) + " machines") +
        "?");
}

std::vector<std::string> SealedCommand::machineKeys(const base::CommandLine& p, const std::string& server,
                                                    const std::string& machine)
{
    std::string why;
    const auto all = enrolled(p, server, &why);

    if (!all)
    {
        std::cerr << "error: the machines' keys can't be read: " << why << "\n";
        return {};
    }

    const auto hasMachine = [&](const auto& m)
    {
        return m.machine == machine;
    };

    const auto it = std::ranges::find_if(*all, hasMachine);

    return it == all->end() ? std::vector<std::string>() : it->keys;
}

std::shared_ptr<PageReader> SealedCommand::reader(const base::CommandLine& p, const std::string& server,
                                                  std::string* why)
{
    const auto known = std::make_shared<std::map<std::string, std::vector<std::string>>>();

    auto readMachineKey = [known, p, server](const std::string& machine)
    {
        // asked for when the first piece is here
        const auto it = known->find(machine);

        return it != known->end() ? it->second : (*known)[machine] = machineKeys(p, server, machine);
    };

    auto reader = std::make_shared<PageReader>(std::move(readMachineKey));

    auto trust = [p, server, found = std::make_shared<std::optional<Trust>>()]
    {
        // asked for when that decides how output is read
        std::string missing;
        if (!*found && !(*found = TrustOption::find(p, TrustOption::fromServer(server), &missing)))
        {
            std::cerr << "note: it can't be told who approved this: " << missing << "\n";

            *found = Trust();
        }

        return **found;
    };

    reader->setTrust(std::move(trust));

    if (!keys::ApprovalKey::available(p.value("key")))
    {
        return reader; // without one it says so when there is output
    }

    std::string problem;
    const auto opening = keys::ApprovalKey::opening(p.value("key"), &problem);

    if (opening.empty() && p.isSet("key"))
    {
        *why = problem;

        return nullptr;
    }

    if (!problem.empty())
    {
        std::cerr << "note: " << problem << "\n"; // a saved key that is not to be had: only a script's output needs it
    }

    for (const std::string& key : opening)
    {
        reader->addKey(key);
    }

    return reader;
}
