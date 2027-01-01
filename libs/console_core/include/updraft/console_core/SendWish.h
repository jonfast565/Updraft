// +--------------------------------------------------------------------------------------------------+
// | File:        SendWish.h                                                                          |
// | Description: What the form for sending a command begins with, when a page opens it.              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/files/Operation.h"
#include "updraft/fleet/CommandAction.h"
#include "updraft/fleet_forms/PushPlanner.h"
#include "updraft/rule_lang/Packages.h"

#include <QString>

#include <optional>

namespace updraft::fleet_ui
{

// What the form for sending a command begins with, when a page opens it. An empty target is asked for.
struct SendWish
{
    fleet::CommandAction action = fleet::CommandAction::Install;
    QString product;
    QString version;
    std::optional<fleet::Packages> packages;
    PushTarget target;
    std::optional<files::Operation> files;
};

} // namespace updraft::fleet_ui
