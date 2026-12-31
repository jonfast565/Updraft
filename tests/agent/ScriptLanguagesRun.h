// +--------------------------------------------------------------------------------------------------+
// | File:        ScriptLanguagesRun.h                                                                |
// | Description: What a script in one of the script languages came to in a test, with its standard   |
// |              and error output.                                                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent_run/ScriptResult.h"

using namespace updraft::agent;
using namespace updraft;

struct ScriptLanguagesRun
{
    ScriptResult result;
    std::string out;
    std::string err;
};
