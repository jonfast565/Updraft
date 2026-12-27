// +--------------------------------------------------------------------------------------------------+
// | File:        Judge.h                                                                             |
// | Description: What a change to the catalogue is judged against: the trust file and the time.      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Time.h"
#include "updraft/model/Trust.h"

namespace updraft::publish
{

struct Judge
{
    const Trust& trust;
    base::TimePoint now;
};

} // namespace updraft::publish
