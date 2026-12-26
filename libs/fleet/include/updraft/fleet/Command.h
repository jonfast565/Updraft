#pragma once
#include "updraft/fleet/Collect.h"
#include "updraft/fleet/Wake.h"
#include "updraft/fleet/DesktopGrant.h"
#include "updraft/fleet/Export.h"
#include "updraft/fleet/Macro.h"
#include "updraft/fleet/Netboot.h"
#include "updraft/fleet/Packages.h"
#include "updraft/fleet/TaskSchedule.h"
#include "updraft/fleet/UserMessage.h"
#include "updraft/fleet/AccountChange.h"
#include "updraft/fleet/Vms.h"
#include "updraft/base/Time.h"

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::fleet {

enum class CommandAction { CheckNow, Pause, Resume, Install, Rollback, RunScript, Fetch, Netboot, Packages, Vm, Job, Desktop, Macro, Terminal, Restart, Collect, Wake, Uninstall, Message, LocalAccount, Manage };

// A named assertion the agent checks after a script exits. It reports whether each one held; the console decides.
struct UPDRAFT_FLEET_EXPORT ScriptCheck {
    enum class Kind { ExitCode, OutputContains, FileExists, Program };
    std::string name;
    Kind kind = Kind::ExitCode;
    std::string value;                 // ExitCode: the number; OutputContains: the text; FileExists / Program: an absolute path
    std::vector<std::string> args;     // Program only
    // Whether it holds, by what the script did: a code counts only of a script that ended by itself. nullopt for a program, which has to be run.
    std::optional<bool> holds(bool ended, std::int64_t exitCode, std::string_view output, const std::function<bool(const std::string &)> &exists) const;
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

    static const std::vector<std::string> &interpreters();   // the ids of ScriptLanguages
    static std::string kindName(ScriptCheck::Kind k);
    static std::optional<ScriptCheck::Kind> kindFromName(std::string_view name);
    // The "script" object of a command, every part checked; false and *why for one bad part.
    static bool read(const base::Json &o, Script *out, std::string *why);
    static base::Json toJson(const Script &s);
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

// Stop, pause or resume work an earlier signed command started on the agent (a script, a fetch, an install, a
// packages command waiting its turn). It names that command by id; the agent decides what the work allows.
struct UPDRAFT_FLEET_EXPORT JobControl {
    enum class Op { Stop, Pause, Resume };
    Op op = Op::Stop;
    std::string command;               // the id of the command whose work it controls

    static std::string opName(Op op);
    static std::optional<Op> opFromName(std::string_view name);
};

// What a publisher asks a set of agents to do. It reaches agents through the (untrusted) fleet server, so it is always
// carried inside a ApprovedCommand and verified before anything in it is believed.
struct UPDRAFT_FLEET_EXPORT Command {
    bool needsTwo = false;                   // two people must sign it: "v":2 on the wire, so the signed bytes say so and older agents refuse it
    std::string id;                        // unique, for the audit log and idempotence
    std::string account;                   // who asks for it (model::Account): one of the signatures has to be theirs
    std::int64_t serial = 0;               // strictly increasing for that account, counted apart for cosign; agents refuse one they have already seen
    base::TimePoint issued{};              // UTC, whole seconds on the wire
    base::TimePoint expires{};             // an agent that sees it later ignores it
    CommandAction action = CommandAction::CheckNow;
    std::string product;                   // Install / Rollback / Uninstall
    std::string version;                   // Install: semantic version
    std::string acceptLicense;             // Install: the licence name the publisher accepts on these machines' behalf (vendor installers)
    bool overrideWindow = false;           // Install: ignore the maintenance window (never the health check)
    Script script;                         // RunScript
    std::string sealedScript;              // RunScript: `script` as it travels, a SealedLetter (sealed_script::ScriptSealer). Machines take no other
    std::optional<TaskSchedule> schedule;  // RunScript: when it runs by itself, none = once, now. Beside the sealed script: the server and a second signer see it
    Fetch fetch;                           // Fetch
    fleet::Netboot netboot;                // Netboot: the boot server's whole set of profiles
    fleet::Packages packages;              // Packages: OS packages to install, remove, or a refresh
    fleet::Vms vms;                        // Vm: virtual machines to create, start, stop, suspend, resume, delete, snapshot or revert
    JobControl job;                        // Job: the work to stop, pause or resume
    DesktopGrant desktop;                  // Desktop: see (and control) one machine's screen
    fleet::Macro macro;                    // Macro: mouse and keyboard input to play
    TerminalGrant terminal;                // Terminal: a shell on one machine
    ManageGrant manage;                    // Manage: the services, processes and log of one machine
    fleet::Collect collect;                // Collect: which of the owner's listed files to send back
    fleet::Wake wake;                      // Wake: the hardware addresses to send Wake-on-LAN packets to
    UserMessage message;                   // Message: what to tell the people at the machines
    AccountChange localAccount;            // LocalAccount: which account of the machines to lock, unlock, or give or take administrator rights
    bool allMachines = false;              // target everybody...
    std::vector<std::string> machines;     // ...or these machine ids (hex)...
    std::vector<std::string> hostGroups;   // ...or machines in any of these groups

    // The grant of an action that opens a live session with one machine through the relay; null for every other.
    const SessionGrant *sessionGrant() const
    {
        if (action == CommandAction::Desktop) return &desktop;
        if (action == CommandAction::Terminal) return &terminal;
        return action == CommandAction::Manage ? &manage : nullptr;
    }
    // A session or administrator rights beyond the usual limits, or for good: only who holds the right `unlimited-time` may sign that.
    bool unusuallyLong() const;
    bool targets(const std::string &machineId, const std::vector<std::string> &groups) const;
    bool inClear() const { return action == CommandAction::RunScript && sealedScript.empty(); }   // no server keeps one, no machine runs one
};

class UPDRAFT_FLEET_EXPORT CommandCodec {
public:
    static constexpr std::size_t kMaxPayloadBytes = 65536;   // a run-script, netboot or macro command, bodies included
    static constexpr std::size_t kMaxSealedBytes = 192 * 1024;   // a run-script whose script is sealed: base64, and a key for each machine
    static constexpr std::size_t kMaxPlainBytes = 8192;      // every other command (and so its list of named machines)
    static std::size_t limitFor(CommandAction a)
    {
        return a == CommandAction::RunScript || a == CommandAction::Netboot || a == CommandAction::Macro ? kMaxPayloadBytes : kMaxPlainBytes;
    }
    static std::string encode(const Command &c);   // compact JSON, sorted keys
    static std::optional<Command> decode(std::string_view json, std::string *why = nullptr);
    static bool validId(std::string_view id);
    static std::string actionName(CommandAction a);
    static std::optional<CommandAction> actionFromName(std::string_view name);
};

} // namespace updraft::fleet
