// +--------------------------------------------------------------------------------------------------+
// | File:        WindowsCalls.h                                                                      |
// | Description: Windows: its API and its registry.                                                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "../WinVersion.h"
#include "SystemCalls.h"
#include "WindowsFiles.h"
#include "WindowsProcesses.h"

#include <filesystem>
#include <string>

namespace updraft::base
{

// Windows: its API and its registry.
class WindowsCalls : public SystemCalls
{
public:
    const ProcessCalls& processes() const override { return m_processes; }

    const FileCalls& files() const override { return m_files; }

    Os os() const override { return Os::Windows; }

    Arch arch() const override;
    std::string machineId() const override;
    std::string hostName() const override;
    std::string homeDir() const override;
    std::string tempDir() const override;
    bool variable(const std::string& name, std::string* value) const override;
    std::string locale() const override;
    std::string kernelVersion() const override;
    SystemStats::Space disk(const std::string& dir) const override;
    std::filesystem::path programFile() const override;
    std::string prettyName() const override;
    SystemStats::CpuTimes cpuTimes() const override;
    SystemStats::Space memory() const override;

private:
    static WinVersion winVersion();

    static std::string registryString(const wchar_t* name);

    static const char* codename(const WinVersion& v);

    WindowsProcesses m_processes;
    WindowsFiles m_files;
};

} // namespace updraft::base
