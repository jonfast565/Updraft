// +--------------------------------------------------------------------------------------------------+
// | File:        PosixCalls.h                                                                        |
// | Description: What macOS, Linux and Haiku answer in the same way.                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "PosixFiles.h"
#include "PosixProcesses.h"
#include "SystemCalls.h"

#include <string>

namespace updraft::base
{

// What macOS, Linux and Haiku answer in the same way.
class PosixCalls : public SystemCalls
{
public:
    const ProcessCalls& processes() const override { return m_processes; }

    const FileCalls& files() const override { return m_files; }

    Arch arch() const override;
    std::string hostName() const override;
    std::string homeDir() const override;
    std::string tempDir() const override;
    std::string accountHome() const override;
    std::int64_t userId() const override;
    bool variable(const std::string& name, std::string* value) const override;
    std::string kernelVersion() const override;
    SystemStats::Space disk(const std::string& dir) const override;

protected:
    virtual std::string noHome() const { return "/"; } // the home folder where $HOME says none

    virtual std::string ownTemp() const { return {}; } // the user's own temporary folder, where the system has one

private:
    PosixProcesses m_processes;
    PosixFiles m_files;
};

} // namespace updraft::base
