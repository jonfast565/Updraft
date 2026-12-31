// +--------------------------------------------------------------------------------------------------+
// | File:        OutputVerb.h                                                                        |
// | Description: updraftctl fleet output: a script's output so far (stdout here, stderr on stderr),  |
// |              then its result; --follow waits for the end.                                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "fleet/FleetVerb.h"

// updraftctl fleet output: a script's output so far (stdout here, stderr on stderr), then its result; --follow waits
// for the end. With --log an install's log (report.install_logs; the ids come from fleet installs).
class OutputVerb : public FleetVerb
{
public:
    using FleetVerb::FleetVerb;

    int run() const override;
};
