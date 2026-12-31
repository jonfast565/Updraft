// +--------------------------------------------------------------------------------------------------+
// | File:        WorkAnswer.h                                                                        |
// | Description: What came of asking for a piece of work to stop, pause or go on.                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <string>

namespace updraft::agent
{

// What came of asking for a piece of work to stop, pause or go on.
struct WorkAnswer
{
    std::string refusal; // "" | no-job | not-stoppable | not-pausable | not-paused | already-paused | cannot-pause
    // it takes effect at the work's next safe point (a script's next poll, an install's next step)
    bool pending = false;
};

} // namespace updraft::agent
