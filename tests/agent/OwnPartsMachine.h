// +--------------------------------------------------------------------------------------------------+
// | File:        OwnPartsMachine.h                                                                   |
// | Description: A Linux machine with a system agent.                                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Fixture.h"
#include "TestEngine.h"
#include "updraft/agent_install/OwnParts.h"
#include "updraft/agent_install/PendingRelease.h"
#include "updraft/base/Fs.h"

#include <filesystem>

namespace fs = std::filesystem;

// A Linux machine with a system agent. The packages only copy files, so it can be played on every system.
struct OwnPartsMachine
{
    Fixture f;
    AgentConfig cfg;
    std::unique_ptr<TestEngine> e;
    int opened = 0;
    static constexpr const char* kPlatform = "linux-x64";

    explicit OwnPartsMachine(const std::string& part);

    std::string id() const { return f.product; }

    std::string dir() const { return OwnParts::place(*OwnParts::find(f.product), cfg)->dir; }

    std::string at(const std::string& file) const { return readAll(dir() + "/" + file); }

    // `lasts`: what the package's stand-in for a service is told (own_part_stand_in.cpp)
    void release(const std::string& version, const std::string& lasts = "60000");

    // As if somebody had put it there by hand, with a program in it.
    void byHand(const std::string& version)
    {
        REQUIRE(writeFile(dir() + "/version", version + "\n"));
        REQUIRE(writeFile(dir() + "/bin/lasts", "60000"));
        fs::copy_file(updraft::base::Fs::path(UPDRAFT_STAND_IN), updraft::base::Fs::path(program()),
                      fs::copy_options::overwrite_existing);
    }

    std::string program() const
    {
        return dir() + "/bin/" + updraft::base::Fs::utf8(updraft::base::Fs::path(UPDRAFT_STAND_IN).filename());
    }

    TestEngine& start();

    std::string installed() const { return f.installed(e->db(), id()); }

    std::string held() const { return PendingRelease::load(e->db(), id()).reason(); }
};
