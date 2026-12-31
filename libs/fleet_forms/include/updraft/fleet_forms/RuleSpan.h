// +--------------------------------------------------------------------------------------------------+
// | File:        RuleSpan.h                                                                          |
// | Description: A stretch of a rule's text and what it is, for highlighting.                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet_forms/Export.h"
#include "updraft/fleet_forms/RuleToken.h"

namespace updraft::fleet_ui
{

struct RuleSpan
{
    int offset;
    int length;
    RuleToken kind;

    friend bool operator==(const RuleSpan& a, const RuleSpan& b)
    {
        return a.offset == b.offset && a.length == b.length && a.kind == b.kind;
    }
};

} // namespace updraft::fleet_ui
