// +--------------------------------------------------------------------------------------------------+
// | File:        AgeingApi.h                                                                         |
// | Description: A server whose data file a test can open too, to let a machine's last report grow   |
// |              old.                                                                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "../../apps/updraft-fleet-server/FleetServer.h"
#include "Api.h"
#include "support/TempDir.h"

using namespace updraft;

// A server whose data file a test can open too, to let a machine's last report grow old.
struct AgeingApi
{
    test::TempDir dir;
    Api api
    {
        [this]
        {
            FleetServer::Options options;
            options.dataFile = dir.filePath("fleet.sqlite");

            return options;
        }()
    };

    void lastSeenDaysAgo(const std::string& machine, int days) const;
};
