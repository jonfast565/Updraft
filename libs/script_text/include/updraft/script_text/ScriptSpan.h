// +--------------------------------------------------------------------------------------------------+
// | File:        ScriptSpan.h                                                                        |
// | Description: A coloured part of one line; offsets are UTF-16 units.                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/script_text/Export.h"
#include "updraft/script_text/ScriptToken.h"

namespace updraft::fleet
{

// A coloured part of one line; offsets are UTF-16 units. Plain text has no span.
struct ScriptSpan
{
    int offset;
    int length;
    ScriptToken kind;

    friend bool operator==(const ScriptSpan& a, const ScriptSpan& b)
    {
        return a.offset == b.offset && a.length == b.length && a.kind == b.kind;
    }
};

} // namespace updraft::fleet
