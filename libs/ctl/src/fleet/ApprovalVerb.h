// +--------------------------------------------------------------------------------------------------+
// | File:        ApprovalVerb.h                                                                      |
// | Description: updraftctl fleet pending, approve and deny: commands that wait for a second person. |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "fleet/FleetVerb.h"
#include "updraft/model/Trust.h"

// updraftctl fleet pending, approve and deny: commands that wait for a second person.
class ApprovalVerb : public FleetVerb
{
public:
    using FleetVerb::FleetVerb;

    int run() const override;

private:
    int withTrust(int (SecondApproval::*verb)() const) const;
    SecondApproval approval(updraft::Trust trust = {}) const;
};
