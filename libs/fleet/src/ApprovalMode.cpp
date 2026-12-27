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

ApprovalMode::Change ApprovalMode::change(Kind to, const TrustFile& file)
{
    Change out;

    if (to == Kind::TwoPeople)
    {
        for (const CommandAction a : kRunsCode)
        {
            out.needsTwo.push_back(CommandCodec::actionName(a));
        }
    }

    std::sort(out.needsTwo.begin(), out.needsTwo.end());

    for (const Account& a : file.accounts)
    {
        std::vector<std::string> may = a.may;

        if (fleetServer(a))
        {
            may = to == Kind::People ? std::vector<std::string>()
                                     : std::vector<std::string>{ Right::kPolicy, Right::kSettings, Right::kSoftware };
        }
        else if (a.kind == Account::Kind::Automation && to == Kind::People)
        {
            may.clear();
        }
        else if (to == Kind::TwoPeople)
        {
            for (const Rights::Entry& e : Rights::table())
            {
                if (e.live)
                {
                    std::erase(may, Rights::of(e.action));
                }
            }
        }

        if (may != a.may)
        {
            out.may.emplace_back(a.id, std::move(may));
        }
    }

    return out;
}

} // namespace updraft::fleet
