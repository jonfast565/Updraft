// +--------------------------------------------------------------------------------------------------+
// | File:        SelfService.h                                                                       |
// | Description: What the person at the machine may see and do for themselves, such as health,       |
// |              services and help.                                                                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
// What whoever sits at this machine may see and do for themselves, over the socket ordinary users reach
// (PortalEndpoint). Each part has a setting of its own (self_service); what is off answers "off".
//   methods: selfService -> {health, programs, services, help, rights}: which there are; health -> what is known now,
//   and `looking` while more is found out;
//            services -> the listed ones as they are; restartService {name} -> begun, what came of it is in `services`
//            and those of HelpKeeper and OwnRights
//   events : healthChanged, servicesChanged, helpChanged, rightsChanged

#include "updraft/agent/Export.h"
#include "updraft/agent/HelpKeeper.h"
#include "updraft/agent/OwnRights.h"
#include "updraft/agent_config/AgentConfig.h"
#include "updraft/base/SystemStats.h"
#include "updraft/ipc/Server.h"
#include "updraft/machine_facts/BackgroundFact.h"
#include "updraft/machine_facts/DiskCollector.h"
#include "updraft/manage/Machine.h"

#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>

namespace updraft::agent
{

class UPDRAFT_AGENT_EXPORT SelfService
{
public:
    struct Host
    {
        std::function<std::string(const std::string& key)> setting; // kept through a restart
        std::function<void(const std::string& key, const std::string& value)> keep;
        std::function<void(const std::string& event)> tell;
        std::function<bool()> restartPlanned; // by the fleet
        BackgroundFact<DiskReport>::Collect disks = &DiskCollector::collect;
        std::function<bool()> restartWanted;                                           // by the system
        std::function<void(const std::string& level, const std::string& text)> record; // into the machine's history
        std::function<void(const HelpRequest& r)> help;                                // empty: there is nobody to ask
        std::function<std::vector<HelpRequest::Problem>()> problems;
        manage::Machine::Make machine; // whose services; empty where nothing is known of them
        OwnRights::Host rights;        // `changed` is filled in here
        std::chrono::milliseconds again = std::chrono::minutes(1); // between two restarts of a service
    };

    SelfService(io::Scheduler& scheduler, const AgentConfig::SelfServe& config, Host host);
    SelfService(const SelfService&) = delete;
    SelfService& operator=(const SelfService&) = delete;

    // nullopt: not one of its methods.
    std::optional<ipc::Reply> handle(const std::string& method, const base::Json& params, const ipc::Peer& peer);
    void alone();                           // no fleet server any more: what one said is dropped
    void advised(const base::Json& answer); // of the fleet server to a report

    OwnRights& rights() { return *m_rights; }

    const HelpKeeper* help() const { return m_help.get(); } // null while it is off

private:
    struct Look
    {
        DiskReport disks;
        double cpu = -1;
        base::SystemStats::Space memory;
        bool restart = false;
        std::int64_t uptime = 0;
    };

    static constexpr auto kFresh = std::chrono::minutes(1);
    static std::string who(const ipc::Peer& peer); // for the history
    static double load(const std::function<bool()>& cancelled);
    Look look(const std::function<bool()>& cancelled) const; // on a thread of its own
    void makeHelp();
    base::Json health();
    base::Json advice() const;

    struct Restarted
    {
        std::string code;
        std::chrono::steady_clock::time_point at;
    };

    using Services = manage::Machine::Found<manage::Service>;
    std::vector<manage::Service>
    listed(const manage::Machine::Stopped& stopped) const; // on a thread of its own, as restarting
    base::Json services();
    std::string restart(const std::string& name, const ipc::Peer& peer); // "" = begun
    void restarted();

    const AgentConfig::SelfServe& m_config;
    Host m_host;
    DiskReport m_before; // a disk that sleeps keeps what was known
    std::string m_at;    // when it was last looked at
    BackgroundFact<Look> m_look;
    BackgroundFact<std::vector<manage::Service>> m_services;
    // the service, "" = none; and who asked
    std::string m_restarting;
    std::string m_by;
    std::map<std::string, Restarted> m_restarts; // by service
    BackgroundFact<std::string> m_restart;
    std::unique_ptr<HelpKeeper> m_help;
    std::unique_ptr<OwnRights> m_rights; // asks m_help
};

} // namespace updraft::agent
