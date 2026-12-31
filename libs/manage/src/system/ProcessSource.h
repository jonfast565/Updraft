// +--------------------------------------------------------------------------------------------------+
// | File:        ProcessSource.h                                                                     |
// | Description: The operating system's list of processes, and how it ends one: a class for each, in |
// |              a file that is built there and nowhere else.                                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/manage/Process.h"

#include <cstdint>
#include <string>
#include <vector>

namespace updraft::manage
{

// The operating system's list of processes, and how it ends one: a class for each, in a file that is built there and
// nowhere else. ProcessSource::here() is the one place that chooses.
class ProcessSource
{
public:
    ProcessSource() = default;
    ProcessSource(const ProcessSource&) = delete;
    ProcessSource& operator=(const ProcessSource&) = delete;
    virtual ~ProcessSource() = default;

    static const ProcessSource& here();

    virtual std::vector<Process> list() const = 0;
    virtual std::string end(std::uint64_t pid, std::uint64_t started, bool force) const = 0; // as ProcessTable::end

    // As its own close button would: "", busy; "force" where only end() can.
    virtual std::string ask(const Process&) const { return "force"; }

    virtual std::string userName(std::uint32_t uid) const { return std::to_string(uid); }

    virtual bool forPerson() const { return true; } // whoever runs this program has programs of their own
};

} // namespace updraft::manage
