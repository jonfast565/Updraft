// +--------------------------------------------------------------------------------------------------+
// | File:        World.h                                                                             |
// | Description: What the made-up machine is and was told; outlives the session's machine.           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/manage/AtStart.h"
#include "updraft/manage/LogLine.h"
#include "updraft/manage/Process.h"
#include "updraft/manage/Service.h"

#include <doctest/doctest.h>

#include <atomic>
#include <cmath>
#include <cstring>
#include <mutex>
#include <vector>

namespace managetest
{

using namespace updraft;
using namespace updraft::manage;

// What the made-up machine is and was told; outlives the session's machine.
struct World
{
    std::mutex lock;
    std::vector<Service> services
    {
        {
            "ssh.service",
            "Secure Shell",
            ServiceState::Running,
            AtStart::On,
            89,
            ""
        },
        {
            "updraftd.service",
            "Updraft",
            ServiceState::Running,
            AtStart::On,
            5,
            "own-service"
        }
    };
    std::vector<Process> processes
    {
        {
            1,
            0,
            7,
            10,
            4096,
            "root",
            "init",
            "/sbin/init",
            "system-process"
        },
        {
            42,
            1,
            1000,
            500,
            8192,
            "anna",
            "worker",
            "worker --password secretword",
            ""
        }
    };
    std::vector<std::string> told;
    std::atomic<bool> slowSearch
    {
        false
    }; // it gets a quarter of the way and goes on until it is told that this is enough
    // live: sent at once, all of them
    std::vector<LogLine> past;
    std::vector<LogLine> live;
    std::atomic<int> slowMs{ 0 };
    std::atomic<bool> flood{ false };
    std::atomic<bool> stopped{ false };
    std::atomic<std::uint64_t> flooded{ 0 };
};

} // namespace managetest
