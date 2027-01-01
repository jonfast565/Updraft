#include "CommandTable.h"

#include "../start/RunningParts.h"
#include "AccountCommand.h"
#include "CollectCommand.h"
#include "FetchCommand.h"
#include "FileJobCommand.h"
#include "MessageCommand.h"
#include "NetbootCommand.h"
#include "PackagesCommand.h"
#include "RestartCommand.h"
#include "ScriptCommand.h"
#include "updraft/agent/GeneralCommands.h"
#include "updraft/agent/InstallCommands.h"
#include "updraft/agent/JobCommand.h"
#include "updraft/agent/SessionCommands.h"
#include "VmCommand.h"
#include "WakeCommand.h"

#include <memory>

namespace updraft::agent
{

void CommandTable::fill(CommandDesk& desk, const Around& around)
{
    const RunningParts& parts = around.parts;

    desk.add(std::make_shared<GeneralCommands>(around.host));
    desk.add(std::make_shared<InstallCommands>(around.host));
    desk.add(std::make_shared<JobCommand>(around.work));
    desk.add(std::make_shared<ScriptCommand>(parts.scripts, parts.tasks));
    desk.add(std::make_shared<FetchCommand>(parts.fetches));
    desk.add(std::make_shared<FileJobCommand>(parts.files, parts.fileJobs, around.trust));
    desk.add(std::make_shared<NetbootCommand>(parts.netboot));
    desk.add(std::make_shared<PackagesCommand>(parts.packages));
    desk.add(std::make_shared<VmCommand>(parts.vms));
    desk.add(std::make_shared<SessionCommands>(parts.sessions));
    desk.add(std::make_shared<RestartCommand>(parts.restarts));
    desk.add(std::make_shared<CollectCommand>(parts.bundles, around.voice));
    desk.add(std::make_shared<WakeCommand>(parts.wakeSender, around.voice));
    desk.add(std::make_shared<MessageCommand>(parts.messages));
    desk.add(std::make_shared<AccountCommand>(around.config, parts.adminTerms, around.voice));
}

} // namespace updraft::agent
