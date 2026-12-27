// +--------------------------------------------------------------------------------------------------+
// | File:        FleetFolder.h                                                                       |
// | Description: A server's root certificate and update folder with the fleet's trust file.          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "../../apps/updraft-fleet-server/FleetServer.h"
#include "support/TempDir.h"
#include "support/TestFleet.h"

using namespace updraft;

// A server's root certificate and update folder with the fleet's trust file.
class FleetFolder
{
public:
    explicit FleetFolder(const test::TestFleet& f);

    FleetTrust& trust() const { return m_trust; }

    void addTo(FleetServer::Options* o) const
    {
        o->rootFile = m_dir.filePath("root.pem");
        o->updates.folder = m_dir.filePath("updates");
    }

private:
    test::TempDir m_dir;
    mutable FleetTrust m_trust;
};
