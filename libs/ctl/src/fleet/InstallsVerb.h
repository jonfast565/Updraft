// +--------------------------------------------------------------------------------------------------+
// | File:        InstallsVerb.h                                                                      |
// | Description: updraftctl fleet installs --machine ID: the machine's recent installs and their log |
// |              ids, newest first.                                                                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "fleet/FleetVerb.h"

// updraftctl fleet installs --machine ID: the machine's recent installs and their log ids, newest first.
class InstallsVerb : public FleetVerb
{
public:
    using FleetVerb::FleetVerb;

    int run() const override;
};
