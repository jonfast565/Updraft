// +--------------------------------------------------------------------------------------------------+
// | File:        StoreFixture.h                                                                      |
// | Description: Builds a retention policy from only the limits a test gives.                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "AlertStore.h"
#include "Assignments.h"
#include "AuditLog.h"
#include "CommandQueue.h"
#include "MachineRegister.h"
#include "MachineStore.h"
#include "ReportStore.h"
#include "Retention.h"
#include "SettingsDesk.h"
#include "support/SealedScripts.h"
#ifdef UPDRAFT_HAVE_POSTGRES
#include "updraft/db_postgres/PostgresDriver.h"
#endif

#include <cstdlib>

// A fleet server's tables on SQLite, and on PostgreSQL when UPDRAFT_TEST_PG_URL names a scratch database, with rows of
// any age: every store takes the time it is given, so nothing here sleeps.

namespace updraft::test
{

inline RetentionPolicy limits(std::optional<int> output, std::optional<int> reports = {},
                              std::optional<int> commands = {}, std::optional<int> audit = {},
                              std::optional<std::int64_t> cap = {})
{
    return RetentionPolicy
    {
        output,
        reports,
        commands,
        audit,
        cap
    };
}

} // namespace updraft::test
