// +--------------------------------------------------------------------------------------------------+
// | File:        CentralSettings.h                                                                   |
// | Description: The settings the fleet made for this machine (<state>/settings.json), over the ones |
// |              in its own agent.json, whose `locks` win.                                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/Export.h"
#include "updraft/agent/MachineCopy.h"
#include "updraft/agent_config/AgentConfig.h"
#include "updraft/base/Json.h"
#include "updraft/base/Time.h"
#include "updraft/model/SettingsKeeper.h"

#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace updraft::agent
{

// The settings the fleet made for this machine (<state>/settings.json), over the ones in its own agent.json, whose
// `locks` win. New ones are read with everything else before they are taken, need a restart of the agent, and are
// undone when the server isn't reached with them (SettingsKeeper).
class UPDRAFT_AGENT_EXPORT CentralSettings
{
public:
    using Log = std::function<void(const std::string& level, const std::string& message)>;
    static constexpr const char* kFile = "/settings.json";
    static constexpr std::size_t kMaxOwn = 1 << 20;

    // What the agent runs with. The machine's own file has to be good by itself. `starting`: the agent starts with it,
    // which is counted while new settings are on trial. `hardware`: of the VM this is, see MachineCopy.
    static std::optional<AgentConfig> load(const std::string& configFile, std::string* err, const Log& log,
                                           bool starting = true, const std::string& hardware = MachineCopy::hardware());

    // The same for a running agent whose own file somebody here changed: no start that says anything about the fleet's
    // settings on trial.
    static std::optional<AgentConfig> again(const std::string& configFile, std::string* err, const Log& log)
    {
        return read(configFile, err, log, true, false, MachineCopy::hardware());
    }

    CentralSettings(const AgentConfig& config, Log log);

    bool on() const { return !m_own.isNull(); } // a config that is not from a file has nothing to lay settings over

    base::Json seen() const { return m_keeper.seen(m_locks); }

    AssignedSoftware::Items assigned() const { return m_keeper.assigned(m_locks); }

    bool denied(const std::string& package) const;

    std::int64_t serial(SettingsSchema::Part part) const { return m_keeper.serial(part); }

    // The answer's "settings". True: there are new ones, and the agent has to start again to use them. What puts
    // software here counts at once.
    bool take(const base::Json& files, const Trust& trust, const std::string& machine, base::TimePoint now);
    void reached(); // the server took a report

    bool onTrial() const { return m_keeper.onTrial(); }

    bool giveUp(); // the server was not reached for long; true = start again with the ones before

private:
    static SettingsKeeper kept(const std::string& file);
    static void keepToken(const AgentConfig& c, const CentralSettings::Log& log);
    static bool write(const std::string& file, const SettingsKeeper& k);

    static std::optional<AgentConfig> read(const std::string& configFile, std::string* err, const Log& log,
                                           bool starting, bool counts, const std::string& hardware);

    static std::string fileOf(const AgentConfig& c) { return c.stateDir + kFile; }

    bool save() const;

    std::string m_file;
    Log m_log;
    base::Json m_own;
    std::vector<std::string> m_locks;
    SettingsKeeper m_keeper;
};

} // namespace updraft::agent
