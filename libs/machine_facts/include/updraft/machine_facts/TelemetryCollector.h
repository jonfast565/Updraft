// +--------------------------------------------------------------------------------------------------+
// | File:        TelemetryCollector.h                                                                |
// | Description: The "telemetry" entry an agent sends when report.telemetry is on: a few scalar      |
// |              facts about the agent and the machine (version, uptime, processor load, memory,     |
// |              space of the state directory's volume, OS, queued reports) for the fleet console    |
// |              and its compliance rules. report.posture adds the protection settings, or sends     |
// |              them alone when telemetry is off.                                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-02                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/fleet/PoolReport.h"
#include "updraft/machine_facts/Export.h"
#include "updraft/machine_facts/OwnedVm.h"

#include <cstdint>
#include <map>
#include <string>

namespace updraft::agent
{

struct AgentConfig;

// The "telemetry" entry an agent sends when report.telemetry is on: a few scalar facts about the agent and the machine
// (version, uptime, processor load, memory, space of the state directory's volume, OS, queued reports) for the fleet
// console and its compliance rules. report.posture adds the protection settings, or sends them alone when telemetry is
// off. Nothing here names a user, a path or an address. report.identify additionally adds the admin's label and the
// host name so people can find the machine.
class UPDRAFT_MACHINE_FACTS_EXPORT TelemetryCollector
{
public:
    struct Inputs
    {
        std::int64_t uptimeSeconds = 0;
        int queuedReports = 0;
        std::string machineHash; // the 32-hex id the server already knows this machine by
        std::string agentVersion;
        double cpuPercent = -1;   // busy share since the previous report, 0..100; -1 when not measured yet
        std::vector<OwnedVm> vms; // the VMs signed commands made here (while the owner's vms is on)
        std::map<std::string, std::vector<std::string>> otherVms; // VmRunner::others()
        base::Json posture = {};                             // PostureRunner's facts, sent only with report.posture
        std::vector<std::string> packages = {};              // the system packages the catalogue has a grant for
        std::map<std::string, fleet::PoolReport> pools = {}; // build pools
        std::optional<int> runnerDays = {}; // until GitHub gives the runner in their templates no more jobs
    };

    static constexpr std::size_t kMaxVmFacts = 16;
    static constexpr std::size_t kMaxSnapshotFacts = 12;
    static constexpr std::size_t kServerMaxFacts = 60; // the server refuses a report with more
    static constexpr std::size_t kMaxKey = 80;
    static constexpr std::size_t kMaxOtherVms = 32;
    static constexpr std::size_t kMaxText = 120; // or a longer text
    static base::Json collect(const AgentConfig& config, const Inputs& in);
    static void addName(const AgentConfig& config,
                        base::Json* report);             // the label and the host name, with report.identify
    static double freeGigabytes(const std::string& dir); // one decimal; -1 when unknown

private:
    static base::Json facts(const AgentConfig& config, const Inputs& in);
    static void loadFacts(const AgentConfig& config, const Inputs& in, base::Json* f);
    static void packageFacts(const AgentConfig& config, const Inputs& in, base::Json* f);
    static void vmFacts(const AgentConfig& config, const Inputs& in, base::Json* f);
    static void poolFacts(const Inputs& in, base::Json* f);
    static void snapshotFacts(const AgentConfig& config, const Inputs& in, base::Json* f);
    static void addWord(std::string* to, const std::string& word); // left out when it does not fit

    template <class Map>
    static std::string names(const Map& named)
    {
        std::string out;

        for (const auto& [name, value] : named)
        {
            addWord(&out, name);
        }

        return out;
    }

    static void otherVmFacts(const Inputs& in, base::Json* f);
    // As many names in each text as fit; `told` counts those of all hypervisors.
    static std::vector<std::string> nameTexts(const std::vector<std::string>& names, std::size_t* told);
    static void setParts(const std::string& key, const std::vector<std::string>& texts, base::Json* f);
    static std::string snapshotText(const vm_hosts::VmSnapshot& s);
};

} // namespace updraft::agent
