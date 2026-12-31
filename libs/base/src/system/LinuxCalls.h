// +--------------------------------------------------------------------------------------------------+
// | File:        LinuxCalls.h                                                                        |
// | Description: Linux: /proc and /etc.                                                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "PosixCalls.h"

#include <filesystem>
#include <string>

namespace updraft::base
{

// Linux: /proc and /etc.
class LinuxCalls : public PosixCalls
{
public:
    Os os() const override { return Os::Linux; }

    std::string machineId() const override;

    std::filesystem::path programFile() const override { return "/proc/self/exe"; }

    std::string prettyName() const override;
    SystemStats::CpuTimes cpuTimes() const override;
    SystemStats::Space memory() const override;

private:
    static std::string firstLine(const char* path);
};

} // namespace updraft::base
