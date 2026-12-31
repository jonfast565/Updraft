#include "updraft/machine_care/WindowsFirewall.h"

#include "FirewallText.h"
#include "updraft/base/Text.h"
#include "updraft/machine_care/Listener.h"

namespace updraft::agent
{

using base::Json;
using base::Text;
using Is = SystemState::Is;

SystemPart::Seen WindowsFirewall::look(const SystemItem&)
{
    const auto profiles = m_api.profiles();

    if (!profiles)
    {
        return { { Is::Unknown, "failed" }, {} };
    }

    Json now = Json::Array{};

    for (const bool on : *profiles)
    {
        now.push(on);
    }

    if (const auto policy = m_api.policy())
    {
        return { *policy ? SystemState{ Is::InPlace, "" } : SystemState{ Is::Elsewhere, "managed" }, now };
    }

    const auto matches = [](bool on)
    {
        return on;
    };

    if (std::ranges::all_of(*profiles, matches))
    {
        return { { Is::InPlace, "" }, now };
    }

    const std::string cut = cutOff();

    return { cut.empty() ? SystemState{ Is::Differs, "" } : SystemState{ Is::Failed, cut }, now };
}

bool WindowsFirewall::fits(const Rule& r, const Listener& l)
{
    if (!(l.udp ? r.udp : r.tcp))
    {
        return false;
    }

    if (!r.ports.empty() && r.ports != "*" && !Listener::holds(r.ports, l.port))
    {
        return false;
    }

    if (!r.block && !r.service.empty() && r.service != "*" && !l.remote && l.port != 3389 && l.port != 22)
    {
        return false; // a rule for one service, and which this is can't be told
    }

    return r.program.empty() || r.program == "System" || Text::lowerUnicode(r.program) == Text::lowerUnicode(l.path);
}

bool WindowsFirewall::lets(const std::vector<Rule>& rules, const Listener& l, int profiles)
{
    const auto matches = [&](const Rule& r)
    {
        return r.block && (r.profiles & profiles) != 0 && fits(r, l);
    };

    if (std::ranges::any_of(rules, matches))
    {
        return false;
    }

    const auto files = [&](const Rule& r)
    {
        return !r.block && (r.profiles & profiles) == profiles && fits(r, l);
    };

    return std::ranges::any_of(rules, files);
}

std::string WindowsFirewall::cutOff() const
{
    const auto listening = m_api.listeners();
    const auto rules = m_api.rules();

    if (!listening || !rules)
    {
        return "listeners-unknown";
    }

    const int profiles = m_api.current();

    const auto letsIn = [&](const Listener& l)
    {
        return lets(*rules, l, profiles);
    };

    return FirewallText::firstShutOut(*listening, m_ours, letsIn);
}

SystemPart::Done WindowsFirewall::apply(const SystemItem&, const Json&)
{
    const std::string why = m_api.set({ true, true, true });

    return { why.empty(), why };
}

SystemPart::Done WindowsFirewall::restore(const SystemItem&, const Json& before)
{
    std::vector<bool> was;

    for (const Json& on : before.array())
    {
        was.push_back(on.asBool());
    }

    if (was.size() != 3)
    {
        return { false, "failed" };
    }

    const std::string why = m_api.set(was);

    return { why.empty(), why };
}

#ifndef _WIN32
std::shared_ptr<SystemPart> WindowsFirewall::here(std::vector<std::string>)
{
    return nullptr;
} // FirewallWindows.cpp has the real one

#endif

} // namespace updraft::agent
