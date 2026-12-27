// +--------------------------------------------------------------------------------------------------+
// | File:        Writer.h                                                                            |
// | Description: Turns a rollout plan's change, rings and approval records into JSON.                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/rollout/ApprovedRing.h"
#include "updraft/rollout/Plan.h"
#include "updraft/rollout/Ring.h"

#include <cctype>

namespace updraft::rollout
{

class Writer
{
public:
    static base::Json list(const std::vector<std::string>& items);

    static base::Json change(const Plan& p);

    static base::Json ring(const Ring& r);

    static base::Json record(const ApprovedRing& r, bool version);

private:
    static base::Json sends(const ApprovedRing& r);
};

} // namespace updraft::rollout
