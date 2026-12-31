// +--------------------------------------------------------------------------------------------------+
// | File:        MachinesVerb.h                                                                      |
// | Description: updraftctl fleet machines: every machine, or those a condition holds for.           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "fleet/FleetVerb.h"

#include <string>

// updraftctl fleet machines: every machine, or those a condition holds for.
class MachinesVerb : public FleetVerb
{
public:
    using FleetVerb::FleetVerb;

    int run() const override;

private:
    static std::string tagsOf(const updraft::base::Json& m);
};
