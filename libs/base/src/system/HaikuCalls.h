// +--------------------------------------------------------------------------------------------------+
// | File:        HaikuCalls.h                                                                        |
// | Description: Haiku: its kernel kit.                                                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "PosixCalls.h"

#include <filesystem>
#include <string>

namespace updraft::base
{

// Haiku: its kernel kit.
class HaikuCalls : public PosixCalls
{
public:
    Os os() const override { return Os::Haiku; }

    std::string machineId() const override;
    std::string rootCertificates() const override;
    std::filesystem::path programFile() const override;
    std::string prettyName() const override;
    SystemStats::CpuTimes cpuTimes() const override;
    SystemStats::Space memory() const override;

protected:
    std::string noHome() const override { return "/boot/home"; } // the one user's; launch_daemon gives a job no HOME

private:
    static std::string keptId(const std::string& file);
};

} // namespace updraft::base
