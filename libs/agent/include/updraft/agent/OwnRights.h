// +--------------------------------------------------------------------------------------------------+
// | File:        OwnRights.h                                                                         |
// | Description: Lets the person at the machine get or ask for administrator rights for a time.      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
// Whoever sits at this machine as its administrator for a time: at once when an administrator allowed that account
// beforehand (self_service.admin), else by asking for it like for help. Whose account it is comes from the system,
// never from what the window says.
//   methods: rights -> {account, admin, known, may, ask, doing, result, state, left_s, minutes, trouble}
//            becomeAdmin {minutes, reason}, endRights, askForRights {minutes, reason}
//   event  : rightsChanged

#include "updraft/agent/Export.h"
#include "updraft/agent/HelpKeeper.h"
#include "updraft/agent_config/AgentConfig.h"
#include "updraft/ipc/Peer.h"
#include "updraft/ipc/Server.h"
#include "updraft/machine_care/AdminTerms.h"
#include "updraft/machine_facts/BackgroundFact.h"

#include <functional>
#include <map>
#include <optional>
#include <string>

namespace updraft::agent
{

class UPDRAFT_AGENT_EXPORT OwnRights
{
public:
    struct Host
    {
        AdminTerms* terms = nullptr; // null: this machine gives no such rights
        bool can = false;            // accounts.enabled, and this agent may change accounts
        BackgroundFact<AccountReport>::Collect accounts;
        std::function<void()> changed;
        std::function<std::string(const ipc::Peer&)> account = &ipc::Peer::localAccount; // "" = none of this computer
    };

    // `help`: null while nobody can be asked.
    OwnRights(io::Scheduler& scheduler, const AgentConfig::SelfServe& config, Host host, HelpKeeper* help);

    bool offered() const; // whether there is anything to show here
    std::optional<ipc::Reply> handle(const std::string& method, const base::Json& params,
                                     const ipc::Peer& peer); // nullopt: not one of its methods
    void changed();                                          // the terms, or the accounts, are not what they were

private:
    int may(const std::string& account) const;             // minutes at most, 0 = not without asking
    std::string refusal(const std::string& account) const; // of an account that could never have a time: "" = it could
    base::Json view(const ipc::Peer& peer);
    std::string become(const base::Json& params, const ipc::Peer& peer);
    std::string ask(const base::Json& params, const ipc::Peer& peer);

    const AgentConfig::SelfServe& m_config;
    Host m_host;
    HelpKeeper* m_help;
    BackgroundFact<AccountReport> m_accounts;
    std::string m_doing;                          // the account it is being done for
    std::map<std::string, std::string> m_results; // by account: why the last try did not work
};

} // namespace updraft::agent
