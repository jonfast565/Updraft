#pragma once
#include "updraft/fleet/Export.h"
#include "updraft/base/Time.h"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::fleet {

enum class CommandAction { CheckNow, Pause, Resume, Install, Rollback };

// What a publisher asks a set of agents to do. It reaches agents through the (untrusted) fleet server, so it is always
// carried inside a SignedCommand and verified before anything in it is believed.
struct UPDRAFT_FLEET_EXPORT Command {
    std::string id;                        // unique, for the audit log and idempotence
    std::int64_t serial = 0;               // strictly increasing per publisher; agents refuse a serial they have already seen
    base::TimePoint issued{};              // UTC, whole seconds on the wire
    base::TimePoint expires{};             // an agent that sees it later ignores it
    CommandAction action = CommandAction::CheckNow;
    std::string product;                   // Install / Rollback
    std::string version;                   // Install: semantic version
    std::string acceptLicense;             // Install: the licence name the publisher accepts on these machines' behalf (vendor installers)
    bool overrideWindow = false;           // Install: ignore the maintenance window (never the health check)
    bool allMachines = false;              // target everybody...
    std::vector<std::string> machines;     // ...or these machine ids (hex)...
    std::vector<std::string> hostGroups;   // ...or machines in any of these groups

    bool targets(const std::string &machineId, const std::vector<std::string> &groups) const;
};

class UPDRAFT_FLEET_EXPORT CommandCodec {
public:
    static constexpr std::size_t kMaxPayloadBytes = 8192;
    static std::string encode(const Command &c);   // compact JSON, sorted keys
    static std::optional<Command> decode(std::string_view json, std::string *why = nullptr);
    static std::string actionName(CommandAction a);
    static std::optional<CommandAction> actionFromName(std::string_view name);
};

} // namespace updraft::fleet
