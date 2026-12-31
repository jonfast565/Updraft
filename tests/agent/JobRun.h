// +--------------------------------------------------------------------------------------------------+
// | File:        JobRun.h                                                                            |
// | Description: The result and both output streams of one system package job run by a test.         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent_work/PackageJob.h"

#include <cstdlib>
#include <string>

using namespace updraft;
using namespace updraft::agent;

struct JobRun
{
    PackageJob::Result result;
    std::string out;
    std::string err;
};
