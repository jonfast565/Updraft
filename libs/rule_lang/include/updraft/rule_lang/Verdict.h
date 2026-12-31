// +--------------------------------------------------------------------------------------------------+
// | File:        Verdict.h                                                                           |
// | Description: Unknown = the machine has not reported the fact, or reported that it could not find |
// |              out (never "pass by default"); NotApplicable = the rule's host group does not       |
// |              include the machine.                                                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once

namespace updraft::fleet
{

// Unknown = the machine has not reported the fact, or reported that it could not find out (never "pass by default");
// NotApplicable = the rule's host group does not include the machine.
// Excepted = it fails and somebody allowed that for a while (RuleException); the engine itself never says so.
enum class Verdict
{
    Pass,
    Fail,
    Unknown,
    NotApplicable,
    Excepted
};

} // namespace updraft::fleet
