#include "PushActions.h"

#include "push/AccountPush.h"
#include "push/CollectPush.h"
#include "push/FetchPush.h"
#include "push/FileJobPush.h"
#include "push/JobPush.h"
#include "push/MacroPush.h"
#include "push/MessagePush.h"
#include "push/NetbootPush.h"
#include "push/PackagesPush.h"
#include "push/ReleasePush.h"
#include "push/ScriptPush.h"
#include "push/VmPush.h"
#include "push/WakePush.h"
#include "updraft/base/CommandLine.h"

#include <algorithm>
#include <map>
#include <memory>

std::unique_ptr<PushAction> PushActions::of(updraft::fleet::CommandAction action, const updraft::base::CommandLine& p)
{
    using updraft::fleet::CommandAction;
    using Make = std::unique_ptr<PushAction> (*)(const updraft::base::CommandLine&);

    static const std::map<CommandAction, Make> kPushes
    {
        {
            CommandAction::RunScript,
            &PushActions::make<ScriptPush>
        },
        {
            CommandAction::Message,
            &PushActions::make<MessagePush>
        },
        {
            CommandAction::LocalAccount,
            &PushActions::make<AccountPush>
        },
        {
            CommandAction::Fetch,
            &PushActions::make<FetchPush>
        },
        {
            CommandAction::FileJob,
            &PushActions::make<FileJobPush>
        },
        {
            CommandAction::Netboot,
            &PushActions::make<NetbootPush>
        },
        {
            CommandAction::Packages,
            &PushActions::make<PackagesPush>
        },
        {
            CommandAction::Vm,
            &PushActions::make<VmPush>
        },
        {
            CommandAction::Job,
            &PushActions::make<JobPush>
        },
        {
            CommandAction::Collect,
            &PushActions::make<CollectPush>
        },
        {
            CommandAction::Wake,
            &PushActions::make<WakePush>
        },
        {
            CommandAction::Macro,
            &PushActions::make<MacroPush>
        },
    };

    const auto known = kPushes.find(action);

    return known == kPushes.end() ? std::make_unique<ReleasePush>(action, p) : known->second(p);
}
