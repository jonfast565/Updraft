// +--------------------------------------------------------------------------------------------------+
// | File:        Progress.h                                                                          |
// | Description: How far an operation is.                                                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <cstdint>
#include <string>

namespace updraft::files
{

// How far an operation is. While `counted` is false, it still looks how much there is.
struct Progress
{
    bool counted = false;
    std::uint64_t bytes = 0;
    std::uint64_t ofBytes = 0;
    std::uint64_t items = 0;
    std::uint64_t ofItems = 0;
    std::uint64_t left = 0; // links and the like, which are left out
    std::string now;        // the file it is at
    std::string half;       // what is half filled there, under a name of its own

    bool operator==(const Progress&) const = default;
};

} // namespace updraft::files
