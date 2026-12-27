// +--------------------------------------------------------------------------------------------------+
// | File:        Flow.h                                                                              |
// | Description: Where a script run goes after a step: on, back, quit, failure, crash or cancel.     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once

namespace updraft::uds::internal
{

enum class Flow
{
    Next,
    Return,
    Quit,
    Fail,
    Crash,
    Cancel
};

} // namespace updraft::uds::internal
