// +--------------------------------------------------------------------------------------------------+
// | File:        TextName.h                                                                          |
// | Description: The word one state of a command's output is stored as, with the note a person reads |
// |              about it.                                                                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Text.h"
#include "updraft/results/Row.h"

namespace updraft::results
{

struct TextName
{
    Row::Text text;
    const char* name;
    const char* note;
};

} // namespace updraft::results
