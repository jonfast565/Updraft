// +--------------------------------------------------------------------------------------------------+
// | File:        Bench.h                                                                             |
// | Description: The class Bench                                                                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-02                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "BuildWorld.h"
#include "Posts.h"
#include "support/TempDir.h"
#include "updraft/agent_work/PoolKeeper.h"

struct Bench
{
    ::updraft::test::TempDir dir;
    BuildWorld world;
    Posts posts;
    std::vector<std::string> said;
    int changes = 0;
    bool hasKey = true;
    std::map<std::string, bool> paused;
    std::unique_ptr<agent::PoolKeeper> keeper;

    std::string file() const { return dir.filePath("pools.json"); }

    void start();

    bool until(const std::function<bool(const fleet::PoolReport&)>& done);
};
