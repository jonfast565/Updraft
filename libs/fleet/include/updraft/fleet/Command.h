// +--------------------------------------------------------------------------------------------------+
// | File:        Command.h                                                                           |
// | Description: What a publisher asks a set of agents to do.                                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Time.h"
#include "updraft/fleet/AccountChange.h"
#include "updraft/fleet/Collect.h"
#include "updraft/fleet/CommandAction.h"
#include "updraft/fleet/DesktopGrant.h"
#include "updraft/fleet/Export.h"
#include "updraft/fleet/Fetch.h"
#include "updraft/fleet/FileJob.h"
#include "updraft/fleet/FilesGrant.h"
#include "updraft/fleet/JobControl.h"
#include "updraft/fleet/Macro.h"
#include "updraft/fleet/ManageGrant.h"
#include "updraft/fleet/Netboot.h"
#include "updraft/fleet/Script.h"
#include "updraft/fleet/SessionGrant.h"
#include "updraft/fleet/TaskSchedule.h"
#include "updraft/fleet/TerminalGrant.h"
#include "updraft/fleet/UserMessage.h"
#include "updraft/fleet/Vms.h"
#include "updraft/fleet/Wake.h"
#include "updraft/rule_lang/Packages.h"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace updraft::fleet
{

// What a publisher asks a set of agents to do. It reaches agents through the (untrusted) fleet server, so it is always
// carried inside a ApprovedCommand and verified before anything in it is believed.
struct UPDRAFT_FLEET_EXPORT Command
{
    bool needsTwo =
        false;      // two people must sign it: "v":2 on the wire, so the signed bytes say so and older agents refuse it
    std::string id; // unique, for the audit log and idempotence
    std::string account; // who asks for it (model::Account): one of the signatures has to be theirs
    std::int64_t serial =
        0; // strictly increasing for that account, counted apart for cosign; agents refuse one they have already seen
    base::TimePoint issued{};  // UTC, whole seconds on the wire
    base::TimePoint expires{}; // an agent that sees it later ignores it
    CommandAction action = CommandAction::CheckNow;
    std::string product; // Install / Rollback / Uninstall
    std::string version; // Install: semantic version
    std::string
        acceptLicense; // Install: the licence name the publisher accepts on these machines' behalf (vendor installers)
    bool overrideWindow = false; // Install: ignore the maintenance window (never the health check)
    Script script;               // RunScript
    std::string
        // RunScript: `script` as it travels, a SealedLetter (sealed_script::ScriptSealer). Machines take no other
        sealedScript;
    std::optional<TaskSchedule>
        // RunScript: when it runs by itself, none = once, now. Beside the sealed script: the server and a second signer
        // see it
        schedule;
    Fetch fetch;              // Fetch
    fleet::Netboot netboot;   // Netboot: the boot server's whole set of profiles
    fleet::Packages packages; // Packages: OS packages to install, remove, or a refresh
    fleet::Vms vms;         // Vm: virtual machines to create, start, stop, suspend, resume, delete, snapshot or revert
    JobControl job;         // Job: the work to stop, pause or resume
    DesktopGrant desktop;   // Desktop: see (and control) one machine's screen
    fleet::Macro macro;     // Macro: mouse and keyboard input to play
    TerminalGrant terminal; // Terminal: a shell on one machine
    ManageGrant manage;     // Manage: the services, processes and log of one machine
    FilesGrant files;       // Files: what is on the disks of one machine
    fleet::FileJob fileJob; // FileJob: one file operation for each machine
    fleet::Collect collect; // Collect: which of the owner's listed files to send back
    fleet::Wake wake;       // Wake: the hardware addresses to send Wake-on-LAN packets to
    UserMessage message;    // Message: what to tell the people at the machines
    AccountChange
        // LocalAccount: which account of the machines to lock, unlock, or give or take administrator rights
        localAccount;
    bool allMachines = false;            // target everybody...
    std::vector<std::string> machines;   // ...or these machine ids (hex)...
    std::vector<std::string> hostGroups; // ...or machines in any of these groups

    // The grant of an action that opens a live session with one machine through the relay; null for every other.
    const SessionGrant* sessionGrant() const
    {
        if (action == CommandAction::Desktop)
        {
            return &desktop;
        }

        if (action == CommandAction::Terminal)
        {
            return &terminal;
        }

        if (action == CommandAction::Files)
        {
            return &files;
        }

        return action == CommandAction::Manage ? &manage : nullptr;
    }

    // A session or administrator rights beyond the usual limits, or for good: only who holds the right `unlimited-time`
    // may sign that.
    bool unusuallyLong() const;
    bool targets(const std::string& machineId, const std::vector<std::string>& groups) const;

    // What only its machines and whoever approves it can read: a script, or a file operation. "" = it has none.
    const std::string& sealed() const { return action == CommandAction::FileJob ? fileJob.sealed : sealedScript; }

    bool inClear() const
    {
        return (action == CommandAction::RunScript || action == CommandAction::FileJob) && sealed().empty();
    } // no server keeps one, no machine runs one
};

} // namespace updraft::fleet
