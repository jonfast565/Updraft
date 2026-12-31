// +--------------------------------------------------------------------------------------------------+
// | File:        PosixProcesses.h                                                                    |
// | Description: What macOS, Linux and Haiku share: signals, and who has an account.                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "ProcessSource.h"

#include <optional>
#include <string>

namespace updraft::manage
{

// What macOS, Linux and Haiku share: signals, and who has an account.
class PosixProcesses : public ProcessSource
{
public:
    std::string end(std::uint64_t pid, std::uint64_t started, bool force) const override;
    std::string userName(std::uint32_t uid) const override;
    bool forPerson() const override;

protected:
    virtual std::optional<Process> one(std::uint64_t pid) const = 0; // as it is now
    virtual std::string tell(const Process& p, bool force) const;
};

} // namespace updraft::manage
