// +--------------------------------------------------------------------------------------------------+
// | File:        TraceEvent.h                                                                        |
// | Description: One executed instruction, for debugging (`updraftctl run --trace`).                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/uds_runtime/Export.h"

#include <map>
#include <string>
#include <utility>
#include <vector>

namespace updraft::uds
{

// One executed instruction, for debugging (`updraftctl run --trace`). Only produced when Host::wantsTrace().
struct TraceEvent
{
    std::string file; // script file name
    int line = 0;
    std::string kind; // "op" | "if" (a condition: ok is its value) | "call" | "abort"
    std::string op;
    std::vector<std::string> args; // expanded (output variables and labels raw)
    bool ok = true;
    std::string error;
    bool dryRun = false;
    int journalRowsBefore = 0;
    int journalRowsAfter = 0;
    std::vector<std::pair<std::string, std::string>> changed; // variables the instruction changed, new values
    std::map<std::string, std::string> vars; // all variables, only on a failing op (for --break-on-fail)
};

} // namespace updraft::uds
