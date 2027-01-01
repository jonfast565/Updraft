// +--------------------------------------------------------------------------------------------------+
// | File:        RunningParts.h                                                                      |
// | Description: The parts of the agent that come with its start, most of them only while its        |
// |              owner's settings ask for them.                                                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "../files/QueueReports.h"
#include "updraft/agent/BundleRunner.h"
#include "updraft/agent/FetchDesk.h"
#include "updraft/agent/MachineReports.h"
#include "updraft/agent/MessageKeeper.h"
#include "updraft/agent/RestartKeeper.h"
#include "updraft/agent/ScriptThread.h"
#include "updraft/agent/SelfService.h"
#include "updraft/agent/TaskRunner.h"
#include "updraft/agent/WakeSender.h"
#include "updraft/agent_run/CommandReports.h"
#include "updraft/agent_run/FileJobs.h"
#include "updraft/agent_run/MachineFiles.h"
#include "updraft/agent_sessions/LiveSessions.h"
#include "updraft/agent_work/NetbootDesk.h"
#include "updraft/agent_work/PackageDesk.h"
#include "updraft/agent_work/VmDesk.h"
#include "updraft/machine_care/AccountKeeper.h"
#include "updraft/machine_care/AdminTerms.h"

#include <memory>

namespace updraft::agent
{

// The parts of the agent that come with its start, most of them only while its owner's settings ask for them. Whoever
// needs one looks for it when it is needed: it may not be there yet, or not at all.
struct RunningParts
{
    std::unique_ptr<CommandReports> told;       // what the fleet hears of its commands
    std::unique_ptr<ScriptThread> scripts;      // signed scripts
    std::unique_ptr<FetchDesk> fetches;         // files the fleet has this machine fetch
    std::unique_ptr<WakeSender> wakeSender;     // while the owner's wake.send is on
    std::unique_ptr<NetbootDesk> netboot;       // the boot server role
    std::unique_ptr<PackageDesk> packages;      // the packages of the operating system
    std::unique_ptr<VmDesk> vms;                // virtual machines
    std::unique_ptr<MachineFiles> files;        // file operations, while the owner's files setting is on
    std::shared_ptr<FileJobs> fileJobs;         // ...and those that commands asked for
    std::unique_ptr<QueueReports> queueReports; // how far they are, for the fleet
    std::unique_ptr<LiveSessions> sessions;     // screen, terminal and tools, live
    std::unique_ptr<MachineReports> reports;    // facts about this machine
    std::unique_ptr<AccountKeeper> accountKeeper;
    std::unique_ptr<AdminTerms> adminTerms;  // also without accounts.enabled: what was given ends all the same
    std::unique_ptr<RestartKeeper> restarts; // while the owner's restart setting is on
    std::unique_ptr<SelfService> self;
    std::unique_ptr<TaskRunner> tasks;       // scripts with times of their own
    std::unique_ptr<MessageKeeper> messages; // while the owner's messages setting is on
    std::unique_ptr<BundleRunner> bundles;   // while the owner's collect is on
};

} // namespace updraft::agent
