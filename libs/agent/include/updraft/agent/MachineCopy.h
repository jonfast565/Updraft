// +--------------------------------------------------------------------------------------------------+
// | File:        MachineCopy.h                                                                       |
// | Description: Tells a copied virtual machine from its original.                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/Export.h"
#include "updraft/base/Json.h"

#include <functional>
#include <string>
#include <string_view>

namespace updraft::agent
{

struct AgentConfig;

// Tells a copied virtual machine from its original. Linux and Windows keep their machine id in a file, so a copy has
// the same one; its virtual hardware has another UUID. An agent that finds one becomes a new machine: an id of its own,
// and nothing of the original's key, settings from the fleet or unfinished work. Only in VMs, and only when both UUIDs
// are known: a computer with a new mainboard stays who it is.
class UPDRAFT_AGENT_EXPORT MachineCopy
{
public:
    static constexpr const char* kFile = "/hardware.json";
    using Log = std::function<void(const std::string& level, const std::string& message)>;

    // This VM's hardware, hashed; "" = not a VM, or not known (a container, no rights to read it, a Mac, whose id is
    // its hardware's anyway).
    static std::string hardware();
    static std::string fromRoot(const std::string& root); // Linux, from / or a fake tree
    static std::string
    fromSmbios(std::string_view table); // the UUID in raw SMBIOS structures, as hex; "" when there is none
    static std::string hashed(std::string_view uuid); // "" for one that makers leave empty or all the same

    // Gives `config` the id this machine has. `starting`: what is found is also kept, and a copy lets go of the
    // original's files.
    static void settle(AgentConfig* config, bool starting, const Log& log, const std::string& hardware);
    // The first sight of this machine, once there is a state folder.
    static void remember(const AgentConfig& config, const std::string& hardware);
    static bool hasOldWork(const std::string& stateDir); // the database is still the original's
    static void oldWorkGone(const std::string& stateDir);
    static bool isCopy(const std::string& stateDir);

private:
    static base::Json read(const std::string& stateDir);
    static bool write(const std::string& stateDir, const base::Json& record);
    static std::string idOf(const AgentConfig& config, const base::Json& record);
};

} // namespace updraft::agent
