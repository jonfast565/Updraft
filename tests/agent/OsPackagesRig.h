// +--------------------------------------------------------------------------------------------------+
// | File:        OsPackagesRig.h                                                                     |
// | Description: A test setup for system package jobs, with a fake apt and a runner that keeps       |
// |              results and output.                                                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "FakeApt.h"
#include "Gate.h"
#include "updraft/agent_work/PackageJob.h"
#include "updraft/agent_work/PackageRunner.h"

#include <cstdlib>
#include <map>
#include <string>

using namespace updraft;
using namespace updraft::agent;

struct OsPackagesRig
{
    test::FakeApt apt;
    std::map<std::string, PackageJob::Result> results;
    std::map<std::string, std::string> output;
    std::string saved;
    std::string pins;
    std::unique_ptr<PackageRunner> runner;

    explicit OsPackagesRig(Gate config, bool root = true);
};
