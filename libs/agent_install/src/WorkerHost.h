// +--------------------------------------------------------------------------------------------------+
// | File:        WorkerHost.h                                                                        |
// | Description: Runs on the worker thread: relays interpreter callbacks to the engine's thread.     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/uds/Host.h"

#include <atomic>
#include <functional>

namespace updraft::agent
{

// Runs on the worker thread: relays interpreter callbacks to the engine's thread.
struct WorkerHost : uds::Host
{
    std::function<void(int, int, const std::string&)> onProgress;
    std::function<void(const std::string&)> onDetail;
    std::function<void(std::int64_t, std::int64_t, const std::string&)> onStep;
    std::atomic<bool>* cancelFlag = nullptr;
    std::atomic<bool>* pauseFlag = nullptr;
    std::function<void(bool holding)> onHold;

    void detail(const std::string& l) override { onDetail(l); }

    void progress(int i, int n, const std::string& d) override { onProgress(i, n, d); }

    void stepProgress(std::int64_t done, std::int64_t total, const std::string& item) override
    {
        if (onStep)
        {
            onStep(done, total, item);
        }
    }

    bool cancelled() override { return cancelFlag && cancelFlag->load(); }

    // A paused install waits here, between two ops, until it is resumed or stopped (a stop then rolls it back).
    void betweenOps() override;
};

} // namespace updraft::agent
