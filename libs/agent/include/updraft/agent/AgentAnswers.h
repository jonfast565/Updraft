// +--------------------------------------------------------------------------------------------------+
// | File:        AgentAnswers.h                                                                      |
// | Description: What the agent tells the window and updraftctl about itself: its state, products,   |
// |              jobs and history.                                                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/Export.h"
#include "updraft/agent_config/ProductConfig.h"
#include "updraft/base/Json.h"
#include "updraft/base/Time.h"

#include <string>
#include <vector>

namespace updraft
{

class ReleaseSource;
class StateDb;

} // namespace updraft

namespace updraft::agent
{

struct AgentConfig;
class InstallDesk;
class MachineIdentity;
class PolicyDesk;
class ReleaseDesk;
class TaskRunner;

// What the agent tells the window and updraftctl about itself: its state, products, jobs and history. It only reads.
class UPDRAFT_AGENT_EXPORT AgentAnswers
{
public:
    // What it reads; all of it belongs to the agent.
    struct Of
    {
        const AgentConfig& config;
        StateDb& db;
        const PolicyDesk& policy;
        const ReleaseDesk& releases;
        const InstallDesk& installs;
        const MachineIdentity& identity;
        const ReleaseSource& source;
    };

    struct Now
    {
        bool paused = false;
        std::string deferral; // why automatic work waits, "" = it doesn't
        base::Json restart;   // the one that is planned, or null
    };

    explicit AgentAnswers(const Of& of)
        : m_of(of)
    {}

    base::Json status(const Now& now) const;
    base::Json products(const std::vector<ProductConfig>& all) const; // an array
    base::Json history(int limit) const;                              // an array, newest first
    base::Json jobs(int limit) const; // recent installs/updates/rollbacks with timing, newest first

    // [{id, name, next?}]: what runs by itself here, without `next` while it is paused; null: nothing does.
    static base::Json schedules(const TaskRunner* tasks, base::TimePoint now);

private:
    base::Json productJson(const ProductConfig& pc) const;
    std::string changeableDir(const ProductConfig& pc) const; // where its setup can change it; "" = it can't

    Of m_of;
};

} // namespace updraft::agent
