// +--------------------------------------------------------------------------------------------------+
// | File:        WindowsFirewall.h                                                                   |
// | Description: Windows' firewall as far as it matters here.                                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/machine_care/Export.h"
#include "updraft/machine_care/Listener.h"
#include "updraft/model/SystemItem.h"
#include "updraft/model/SystemPart.h"

#include <functional>
#include <memory>
#include <string>
#include <vector>

// The system's firewall, for SystemKeeper. It is switched on only when that cuts nobody off: whoever waits for
// connections that people or the fleet need (remote sign-in, Updraft's own servers) must have a rule that lets it in.

namespace updraft::agent
{

// Windows' firewall as far as it matters here. What asks Windows is in FirewallWindows.cpp.
class UPDRAFT_MACHINE_CARE_EXPORT WindowsFirewall : public SystemPart
{
public:
    struct Rule
    {
        std::string ports;
        std::string program;
        std::string service;
        bool tcp = true;
        bool udp = true;
        int profiles = 0;
        bool block = false;
    }; // enabled ones for what comes in; "" and "*" = any

    struct Api
    {
        std::function<std::optional<std::vector<bool>>()> profiles; // domain, private, public
        std::function<std::string(const std::vector<bool>&)> set;   // "" or why not
        std::function<int()> current;                               // the profiles of the networks it is on, as bits
        std::function<std::optional<std::vector<Rule>>()> rules;
        std::function<std::optional<std::vector<Listener>>()> listeners;
        std::function<std::optional<bool>()> policy; // a group policy says that it is on, or off
    };

    WindowsFirewall(Api api, std::vector<std::string> ours)
        : m_api(std::move(api)),
          m_ours(std::move(ours))
    {}

    static std::shared_ptr<SystemPart> here(std::vector<std::string> ours);
    Seen look(const SystemItem&) override;
    Done apply(const SystemItem&, const base::Json& now) override;
    Done restore(const SystemItem&, const base::Json& before) override;
    // As in Windows, one rule that blocks beats all that allow. One that may be about this program counts as blocking
    // it.
    static bool lets(const std::vector<Rule>& rules, const Listener& l, int profiles);

private:
    static bool fits(const Rule& r, const Listener& l);
    std::string cutOff() const;
    Api m_api;
    std::vector<std::string> m_ours;
};

} // namespace updraft::agent
