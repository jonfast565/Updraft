// +--------------------------------------------------------------------------------------------------+
// | File:        InputCount.h                                                                        |
// | Description: How much was typed and clicked, for the history: never what.                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/desk/InputEvent.h"

namespace updraft::desk
{

// How much was typed and clicked, for the history: never what.
struct InputCount
{
    int characters = 0;
    int keys = 0;
    int clicks = 0;

    void note(const InputEvent& e);
};

} // namespace updraft::desk
