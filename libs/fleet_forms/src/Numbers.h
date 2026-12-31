// +--------------------------------------------------------------------------------------------------+
// | File:        Numbers.h                                                                           |
// | Description: What a ring's numbers are chosen from, and how one is said.                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/rollout/GuardRail.h"
#include "updraft/rollout/Ring.h"

#include <QtQml/qqmlregistration.h>
#include <QList>

namespace updraft::fleet_ui
{

// What a ring's numbers are chosen from, and how one is said.
struct Numbers
{
    const char* what;
    int rollout::Ring::* plain;
    int rollout::GuardRail::* guard;
    QList<int> usual;
};

} // namespace updraft::fleet_ui
