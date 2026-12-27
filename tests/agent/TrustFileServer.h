// +--------------------------------------------------------------------------------------------------+
// | File:        TrustFileServer.h                                                                   |
// | Description: A fleet server on a local port that serves a test fleet's trust file and says what  |
// |              each machine has of it.                                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "../../apps/updraft-fleet-server/FleetServer.h"
#include "Fixture.h"
#include "support/TempDir.h"
#include "support/TestFleet.h"

#include <memory>

struct TrustFileServer
{
    test::TempDir updates;
    std::unique_ptr<FleetServer> server;

    TrustFileServer();

    std::string url() const { return "http://127.0.0.1:" + std::to_string(server->port()); }

    void has(const test::TestFleet& fleet) const
    {
        REQUIRE(writeFile(updates.filePath("trust.json"), fleet.json()));
        REQUIRE(writeFile(updates.filePath("trust.json.sig"), fleet.sig()));
    }

    base::Json trustOf(const std::string& machine) const;
};
