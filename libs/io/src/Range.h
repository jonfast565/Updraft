// +--------------------------------------------------------------------------------------------------+
// | File:        Range.h                                                                             |
// | Description: A block of IP addresses: where it starts and how many leading bits count.           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <span>
#include <vector>

namespace updraft::io
{

struct Range
{
    std::vector<unsigned char> start;
    int bits;

    bool holds(std::span<const unsigned char> a) const;
};

} // namespace updraft::io
