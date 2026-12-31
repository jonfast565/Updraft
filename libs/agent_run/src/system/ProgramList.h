// +--------------------------------------------------------------------------------------------------+
// | File:        ProgramList.h                                                                       |
// | Description: Each process with the path of its program, as the system names it: a real path.     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace updraft::agent
{

// Each process with the path of its program, as the system names it: a real path. A class for each system.
class ProgramList
{
public:
    using Programs = std::vector<std::pair<std::int64_t, std::string>>;

    ProgramList() = default;
    ProgramList(const ProgramList&) = delete;
    ProgramList& operator=(const ProgramList&) = delete;
    virtual ~ProgramList() = default;

    static const ProgramList& here();

    virtual Programs programs() const { return {}; } // Haiku: none can be read yet

    virtual std::string comparable(std::string path) const { return path; }
};

} // namespace updraft::agent
