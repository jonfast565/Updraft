// +--------------------------------------------------------------------------------------------------+
// | File:        Machine.h                                                                           |
// | Description: A rig whose agent can serve HTTP: on a port nobody uses.                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Rig.h"

using namespace updraft;

// A rig whose agent can serve HTTP: on a port nobody uses.
struct Machine : test::Rig
{
    Machine();
};
