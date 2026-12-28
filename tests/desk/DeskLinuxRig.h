// +--------------------------------------------------------------------------------------------------+
// | File:        DeskLinuxRig.h                                                                      |
// | Description: A private D-Bus with a fake desktop portal on it, for testing Linux screen sharing. |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "FakePortal.h"
#include "PrivateBus.h"
#ifdef UPDRAFT_TEST_DBUS
#include "../../libs/desk/src/linux/Portal.h"
#endif

#ifdef UPDRAFT_TEST_DBUS
#include <algorithm>
#include <unistd.h>
#endif
#include <cstring>
#ifdef UPDRAFT_TEST_DBUS
#include <doctest/doctest.h>

#include <cmath>
#endif

using namespace updraft;
using namespace updraft::desk;
#ifdef UPDRAFT_TEST_DBUS
struct DeskLinuxRig
{
    PrivateBus bus;
    FakePortal fake;
    std::unique_ptr<Portal> portal;
    std::string err;

    DeskLinuxRig()
    {
        REQUIRE(bus.start());
        REQUIRE(fake.start(bus.address));

        auto otherBus = Bus::open(bus.address, &err);

        REQUIRE_MESSAGE(otherBus, err);
        portal = std::make_unique<Portal>(std::move(otherBus));
    }
};

#endif
