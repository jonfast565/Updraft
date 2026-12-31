// +--------------------------------------------------------------------------------------------------+
// | File:        FilesVerb.h                                                                         |
// | Description: updraftctl fleet files: what collect sent back, saved as an archive.                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "fleet/FleetVerb.h"

// updraftctl fleet files: what collect sent back, saved as an archive.
class FilesVerb : public FleetVerb
{
public:
    using FleetVerb::FleetVerb;

    int run() const override;
};
