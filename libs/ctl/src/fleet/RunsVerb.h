// +--------------------------------------------------------------------------------------------------+
// | File:        RunsVerb.h                                                                          |
// | Description: updraftctl fleet runs: how a script went that runs at times of its own.             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "fleet/FleetVerb.h"

// updraftctl fleet runs: how a script went that runs at times of its own.
class RunsVerb : public FleetVerb
{
public:
    using FleetVerb::FleetVerb;

    int run() const override;
};
