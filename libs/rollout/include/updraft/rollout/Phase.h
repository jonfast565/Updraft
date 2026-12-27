// +--------------------------------------------------------------------------------------------------+
// | File:        Phase.h                                                                             |
// | Description: Where a rollout stands: ready for the next ring, waiting for results, soaking,      |
// |              halted or done.                                                                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once

namespace updraft::rollout
{

enum class Phase
{
    Ready,
    Waiting,
    Soaking,
    Halted,
    Done
};

} // namespace updraft::rollout
