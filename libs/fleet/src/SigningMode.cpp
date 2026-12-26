#include "updraft/fleet/SigningMode.h"

#include "updraft/fleet/Signers.h"

#include <algorithm>

namespace updraft::fleet {

namespace {
const std::vector<std::pair<SigningMode::Kind, std::string>> &names()
{
    static const std::vector<std::pair<SigningMode::Kind, std::string>> all{{SigningMode::Kind::Central, "central"}, {SigningMode::Kind::TwoPeople, "two-people"}, {SigningMode::Kind::People, "people"}};
    return all;
}

// Those that can run something of the signer's choosing, or let somebody.
constexpr CommandAction kRunsCode[] = {CommandAction::RunScript, CommandAction::Packages, CommandAction::Vm, CommandAction::Netboot, CommandAction::Macro, CommandAction::LocalAccount};
}

std::optional<SigningMode::Kind> SigningMode::parse(std::string_view name)
{
    for (const auto &[kind, text] : names()) if (text == name) return kind;
    return std::nullopt;
}

std::string SigningMode::name(Kind k)
{
    for (const auto &[kind, text] : names()) if (kind == k) return text;
    return {};
}

bool SigningMode::fleetServer(const Account &a) { return a.kind == Account::Kind::Service && !a.allows(Right::kRelease) && !a.allows(Right::kActivation); }

SigningMode::Change SigningMode::change(Kind to, const TrustFile &file)
{
    Change out;
    if (to == Kind::TwoPeople) for (const CommandAction a : kRunsCode) out.cosign.push_back(CommandCodec::actionName(a));
    std::sort(out.cosign.begin(), out.cosign.end());
    for (const Account &a : file.accounts) {
        std::vector<std::string> may = a.may;
        if (fleetServer(a)) may = to == Kind::People ? std::vector<std::string>() : std::vector<std::string>{Right::kPolicy, Right::kSettings, Right::kSoftware};
        else if (a.kind == Account::Kind::Automation && to == Kind::People) may.clear();
        else if (to == Kind::TwoPeople)
            for (const Rights::Entry &e : Rights::table()) if (e.live) std::erase(may, Rights::of(e.action));
        if (may != a.may) out.may.emplace_back(a.id, std::move(may));
    }
    return out;
}

} // namespace updraft::fleet
