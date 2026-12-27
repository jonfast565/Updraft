// +--------------------------------------------------------------------------------------------------+
// | File:        FlowChain.h                                                                         |
// | Description: Callback sequencing helper: the first non-Next flow wins, later steps are skipped.  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Flow.h"

namespace updraft::uds::internal
{

// Callback sequencing helper: the first non-Next flow wins, later steps are skipped.
struct FlowChain
{
    Flow flow = Flow::Next;

    bool ok() const { return flow == Flow::Next; }

    void step(Flow f)
    {
        if (flow == Flow::Next)
        {
            flow = f;
        }
    }
};

} // namespace updraft::uds::internal
