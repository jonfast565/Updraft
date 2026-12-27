// +--------------------------------------------------------------------------------------------------+
// | File:        Rig.h                                                                               |
// | Description: What founding a fleet needs, in a temporary folder: key ring, server run as a plain |
// |              process and what a person enters.                                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "support/LastingStore.h"
#include "support/ServerProcess.h"
#include "support/TempDir.h"
#include "updraft/fleet_setup/NewFleet.h"

#include <doctest/doctest.h>

#include <cmath>

using namespace updraft;

struct Rig
{
    test::TempDir dir;
    std::shared_ptr<test::ServerProcess> server = std::make_shared<test::ServerProcess>();
    std::shared_ptr<test::LastingStore> store = std::make_shared<test::LastingStore>();
    keys::KeyRing ring
    {
        store,
        {}
    };
    keys::KnownFleet known{ std::string() };
    std::string folder = dir.path() + "/fleet";
    fleet_setup::NewFleet fleet
    {
        {
            FLEET_SERVER_EXE,
            folder,
            server,
            base::PasswordHash::cheapest()
        },
        ring,
        known
    };
    fleet_setup::NewFleet::Wanted wanted
    {
        "Example Ltd",
        "Alex",
        "Alex from IT",
        "a few good words",
        test::ServerProcess::freePort(),
        {},
        {},
        {}
    };
};
