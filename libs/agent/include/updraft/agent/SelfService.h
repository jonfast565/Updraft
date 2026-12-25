#pragma once
// What whoever sits at this machine may see and do for themselves, over the socket ordinary users reach (PortalEndpoint). Each part has a
// setting of its own (self_service); what is off answers "off".
//   methods: selfService -> {health}; health -> what is known now, and `looking` while more is found out
//   events : healthChanged

#include "updraft/agent/AgentConfig.h"
#include "updraft/agent/BackgroundFact.h"
#include "updraft/agent/DiskCollector.h"
#include "updraft/agent/Export.h"
#include "updraft/base/SystemStats.h"
#include "updraft/ipc/Server.h"

#include <functional>
#include <memory>
#include <optional>
#include <string>

namespace updraft::agent {

class UPDRAFT_AGENT_EXPORT SelfService {
public:
    struct Host {
        std::function<std::string(const std::string &key)> setting;                              // kept through a restart
        std::function<void(const std::string &key, const std::string &value)> keep;
        std::function<void(const std::string &event)> tell;
        std::function<bool()> restartPlanned;                                                    // by the fleet
        BackgroundFact<DiskReport>::Collect disks = &DiskCollector::collect;
        std::function<bool()> restartWanted;                                                     // by the system
    };
    SelfService(io::Scheduler &scheduler, const AgentConfig::SelfServe &config, Host host);
    SelfService(const SelfService &) = delete;
    SelfService &operator=(const SelfService &) = delete;

    // nullopt: not one of its methods.
    std::optional<ipc::Reply> handle(const std::string &method, const base::Json &params);
    void alone();                                              // no fleet server any more: what one said is dropped
    void advised(const base::Json &answer);                    // of the fleet server to a report

private:
    struct Look { DiskReport disks; double cpu = -1; base::SystemStats::Space memory; bool restart = false; std::int64_t uptime = 0; };
    static constexpr auto kFresh = std::chrono::minutes(1);
    static double load(const std::function<bool()> &cancelled);
    Look look(const std::function<bool()> &cancelled) const;   // on a thread of its own
    base::Json health();
    base::Json advice() const;

    const AgentConfig::SelfServe &m_config;
    Host m_host;
    DiskReport m_before;                                       // a disk that sleeps keeps what was known
    std::string m_at;                                          // when it was last looked at
    BackgroundFact<Look> m_look;
};

} // namespace updraft::agent
