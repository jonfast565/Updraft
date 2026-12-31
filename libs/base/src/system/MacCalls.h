// +--------------------------------------------------------------------------------------------------+
// | File:        MacCalls.h                                                                          |
// | Description: macOS: IOKit, CoreFoundation and Mach.                                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "PosixCalls.h"

#include <filesystem>
#include <string>

namespace updraft::base
{

// macOS: IOKit, CoreFoundation and Mach.
class MacCalls : public PosixCalls
{
public:
    Os os() const override { return Os::MacOS; }

    std::string machineId() const override;
    std::string locale() const override;
    std::filesystem::path programFile() const override;
    std::string prettyName() const override;
    SystemStats::CpuTimes cpuTimes() const override;
    SystemStats::Space memory() const override;

protected:
    std::string ownTemp() const override;
};

} // namespace updraft::base
