// +--------------------------------------------------------------------------------------------------+
// | File:        Answer.h                                                                            |
// | Description: What one machine's latest report says about this rollout.                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Time.h"
#include "updraft/rollout/Export.h"

namespace updraft::rollout
{

// What one machine's latest report says about this rollout.
struct UPDRAFT_ROLLOUT_EXPORT Answer
{
    enum class Outcome
    {
        Healthy, // it reported success and still stands by it
        Failed,  // it failed, or went back
        Refused, // its owner's settings said no: neither healthy nor failed
        Waiting, // running, held, cancelled, offline, or something this version doesn't know
    };
    std::string machine;
    int ring = 0;
    Outcome outcome = Outcome::Waiting;
    base::TimePoint at{};
    std::string detail; // a few words for a person: "health", "offline since", ...
};

} // namespace updraft::rollout
