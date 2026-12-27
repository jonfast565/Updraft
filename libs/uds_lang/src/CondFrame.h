// +--------------------------------------------------------------------------------------------------+
// | File:        CondFrame.h                                                                         |
// | Description: The state of one open preprocessor conditional: whether its branch is kept and      |
// |              whether one was taken.                                                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once

namespace updraft::uds
{

struct CondFrame
{
    bool parentActive;
    bool active; // this branch emits
    bool taken;  // some branch already taken
    bool seenElse = false;
    int line;
};

} // namespace updraft::uds
