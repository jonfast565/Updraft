// +--------------------------------------------------------------------------------------------------+
// | File:        Posts.h                                                                             |
// | Description: What the keeper's thread posts, run by the test.                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-02                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/io/Scheduler.h"

#include <mutex>
#include <vector>

using namespace updraft;

// What the keeper's thread posts, run by the test.
struct Posts : io::Scheduler
{
    std::mutex lock;
    std::vector<Callback> waiting;

    void post(Callback cb) override
    {
        const std::lock_guard hold(lock);

        waiting.push_back(std::move(cb));
    }

    TimerId after(std::chrono::milliseconds, Callback) override { return 1; }

    void cancel(TimerId) override {}

    void run();
};
