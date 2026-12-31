// +--------------------------------------------------------------------------------------------------+
// | File:        ComplianceVerb.h                                                                    |
// | Description: updraftctl fleet compliance: which machines fail which rule.                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "fleet/FleetVerb.h"

// updraftctl fleet compliance: which machines fail which rule.
class ComplianceVerb : public FleetVerb
{
public:
    using FleetVerb::FleetVerb;

    int run() const override;

private:
    int csv(const updraft::base::Json& rules) const;
};
