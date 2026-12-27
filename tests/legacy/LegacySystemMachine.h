// +--------------------------------------------------------------------------------------------------+
// | File:        LegacySystemMachine.h                                                               |
// | Description: A pretend old machine with system settings to keep, for the tests of the old        |
// |              clients.                                                                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "FakeAccess.h"
#include "FakeMachine.h"
#include "Ground.h"

using namespace updraft;

class LegacySystemMachine : public test::FakeMachine
{
public:
    LegacySystemMachine()
    {
        ground = &floor;
        keeps = &access;
    }

    test::Ground floor;
    test::FakeAccess access;
};
