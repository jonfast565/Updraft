#pragma once
#include "updraft/fleet/Export.h"
#include "updraft/fleet/Netboot.h"
#include "updraft/fleet/Packages.h"
#include "updraft/fleet/Vms.h"
#include "updraft/base/Time.h"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::fleet {

enum class CommandAction { CheckNow, Pause, Resume, Install, Rollback, RunScript, Fetch, Netboot, Packages, Vm };

// A named assertion the agent checks after a script exits. It reports whether each one held; the console decides.
struct UPDRAFT_FLEET_EXPORT ScriptCheck {
    enum class Kind { ExitCode, OutputContains, FileExists, Program };
    std::string name;
    Kind kind = Kind::ExitCode;
    std::string value;                 // ExitCode: the number; OutputContains: the text; FileExists / Program: an absolute path
    std::vector<std::string> args;     // Program only
};

// A script carried inside the signed command: the signature covers the body, so nothing is fetched or trusted separately.
struct UPDRAFT_FLEET_EXPORT Script {
    static constexpr std::size_t kMaxBody = 48 * 1024;
    static constexpr std::size_t kMaxArgs = 32;
    static constexpr std::size_t kMaxChecks = 16;
    static constexpr int kDefaultTimeoutSec = 30 * 60;
    static constexpr int kMaxTimeoutSec = 240 * 60;
    std::string interpreter;           // one of Script::interpreters()
    std::string body;
    std::vector<std::string> args;
    int timeoutSec = kDefaultTimeoutSec;
    std::vector<ScriptCheck> checks;

    static const std::vector<std::string> &interpreters();
    static std::string kindName(ScriptCheck::Kind k);
    static std::optional<ScriptCheck::Kind> kindFromName(std::string_view name);
};

// A file to download into the agent's downloads folder (an ISO, a disk image). The signed hash and size are the file's
// identity: the host only serves the bytes. The agent chooses the folder; the command names only the file.
struct UPDRAFT_FLEET_EXPORT Fetch {
    static constexpr std::int64_t kMaxSize = std::int64_t(64) << 30;   // 64 GiB
    std::string name;                  // a bare file name: letters, digits, . _ + -, not starting with a dot
    std::string url;                   // https, or http to this machine (a local mirror); no credentials or fragment
    std::string sha256;                // lower-case hex
    std::int64_t size = 0;

    static bool validName(std::string_view name);
    static bool validUrl(std::string_view url);
};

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
    Script script;                         // RunScript
    Fetch fetch;                           // Fetch
    fleet::Netboot netboot;                // Netboot: the boot server's whole set of profiles
    fleet::Packages packages;              // Packages: OS packages to install, remove, or a refresh
    fleet::Vms vms;                        // Vm: virtual machines to create, start, stop or delete
    bool allMachines = false;              // target everybody...
    std::vector<std::string> machines;     // ...or these machine ids (hex)...
    std::vector<std::string> hostGroups;   // ...or machines in any of these groups

    bool targets(const std::string &machineId, const std::vector<std::string> &groups) const;
};

class UPDRAFT_FLEET_EXPORT CommandCodec {
public:
    static constexpr std::size_t kMaxPayloadBytes = 65536;   // a run-script or netboot command, bodies included
    static constexpr std::size_t kMaxPlainBytes = 8192;      // every other command (and so its list of named machines)
    static std::size_t limitFor(CommandAction a)
    {
        return a == CommandAction::RunScript || a == CommandAction::Netboot ? kMaxPayloadBytes : kMaxPlainBytes;
    }
    static std::string encode(const Command &c);   // compact JSON, sorted keys
    static std::optional<Command> decode(std::string_view json, std::string *why = nullptr);
    static std::string actionName(CommandAction a);
    static std::optional<CommandAction> actionFromName(std::string_view name);
};

} // namespace updraft::fleet
