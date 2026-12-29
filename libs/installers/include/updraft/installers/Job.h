// +--------------------------------------------------------------------------------------------------+
// | File:        Job.h                                                                               |
// | Description: Whoever waits for an installer: hears how far it is, and may stop it.               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-29                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <cstdint>
#include <functional>

namespace updraft::installers
{

// Whoever waits for an installer: hears how far it is, and may stop it.
struct Job
{
    std::function<bool()> cancelled;
    std::function<void(std::int64_t done, std::int64_t total)> progress; // bytes of the files

    bool stopped() const { return cancelled && cancelled(); }
};

} // namespace updraft::installers
