// +--------------------------------------------------------------------------------------------------+
// | File:        SystemCalls.h                                                                       |
// | Description: What only the operating system can answer.                                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Arch.h"
#include "updraft/base/Os.h"
#include "updraft/base/SystemStats.h"

#include <cstdint>
#include <filesystem>
#include <string>

namespace updraft::base
{

class FileCalls;
class ProcessCalls;

// What only the operating system can answer. Each has a class of its own, in a file that is built there and nowhere
// else; SystemCalls::here() is the one place that chooses.
class SystemCalls
{
public:
    SystemCalls() = default;
    SystemCalls(const SystemCalls&) = delete;
    SystemCalls& operator=(const SystemCalls&) = delete;
    virtual ~SystemCalls() = default;

    static const SystemCalls& here();

    virtual const ProcessCalls& processes() const = 0;
    virtual const FileCalls& files() const = 0;

    virtual Os os() const = 0;
    virtual Arch arch() const = 0;             // the CPU the process runs on
    virtual std::string machineId() const = 0; // "" when it has none
    virtual std::string hostName() const = 0;

    virtual std::string rootCertificates() const { return {}; } // where the TLS libraries don't find them

    virtual std::string homeDir() const = 0; // '/' separators, no trailing '/'
    virtual std::string tempDir() const = 0;

    virtual std::string accountHome() const { return {}; } // what the account's record says, whatever $HOME is

    virtual std::int64_t userId() const { return -1; }

    virtual bool variable(const std::string& name, std::string* value) const = 0; // of the environment, as UTF-8

    virtual std::string locale() const { return {}; } // "" where only the environment says it

    virtual std::filesystem::path programFile() const = 0; // this program; empty when it can't be told
    virtual std::string prettyName() const = 0;            // the system and its version, for people
    virtual std::string kernelVersion() const = 0;

    virtual SystemStats::CpuTimes cpuTimes() const = 0;
    virtual SystemStats::Space memory() const = 0;
    virtual SystemStats::Space disk(const std::string& dir) const = 0;
};

} // namespace updraft::base
