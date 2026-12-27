#include "updraft/fleet/ApprovalMode.h"

#include "updraft/fleet/CommandCodec.h"
#include "updraft/fleet/Rights.h"

#include <algorithm>

namespace updraft::fleet
{

namespace
{

// Those that can run something of the approver's choosing, or let somebody.
constexpr CommandAction kRunsCode[] =
{
    CommandAction::RunScript, CommandAction::Packages, CommandAction::Vm, CommandAction::Netboot, CommandAction::Macro,
    CommandAction::LocalAccount
};

}

const std::vector<std::pair<ApprovalMode::Kind, std::string>>& ApprovalMode::names()
{
    static const std::vector<std::pair<ApprovalMode::Kind, std::string>> all
    {
        {
            ApprovalMode::Kind::Central,
            "central"
        },
        {
            ApprovalMode::Kind::TwoPeople,
            "two-people"
        },
        {
            ApprovalMode::Kind::People,
            "people"
        }
    };

    return all;
}

std::optional<ApprovalMode::Kind> ApprovalMode::parse(std::string_view name)
{
    for (const auto& [kind, text] : names())
    {
        if (text == name)
        {
            return kind;
        }
    }

    return std::nullopt;
}

std::string ApprovalMode::name(Kind k)
{
    for (const auto& [kind, text] : names())
    {
        if (kind == k)
        {
            return text;
        }
    }

    return {};
}

bool ApprovalMode::fleetServer(const Account& a)
{
    return a.kind == Account::Kind::Service && !a.allows(Right::kRelease) && !a.allows(Right::kActivation);
}

std::vector<std::string> ApprovalMode::rightsUnder(Kind to, const Account& account)
{
    if (fleetServer(account))
    {
        return to == Kind::People ? std::vector<std::string>()
                                  : std::vector<std::string>{ Right::kPolicy, Right::kSettings, Right::kSoftware };
    }

    if (account.kind == Account::Kind::Automation && to == Kind::People)
    {
        return {};
    }

    std::vector<std::string> may = account.may;

    if (to != Kind::TwoPeople)
    {
        return may;
    }

    for (const Rights::Entry& entry : Rights::table())
    {
        if (entry.live)
        {
            std::erase(may, Rights::of(entry.action));
        }
    }

    return may;
}

ApprovalMode::Change ApprovalMode::change(Kind to, const TrustFile& file)
{
    Change out;

    if (to == Kind::TwoPeople)
    {
        for (const CommandAction action : kRunsCode)
        {
            out.needsTwo.push_back(CommandCodec::actionName(action));
        }
    }

    std::sort(out.needsTwo.begin(), out.needsTwo.end());

    for (const Account& account : file.accounts)
    {
        std::vector<std::string> may = rightsUnder(to, account);
        if (may != account.may)
        {
            out.may.emplace_back(account.id, std::move(may));
        }
    }

    return out;
}

} // namespace updraft::fleet
