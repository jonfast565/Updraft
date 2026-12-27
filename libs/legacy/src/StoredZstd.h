// +--------------------------------------------------------------------------------------------------+
// | File:        StoredZstd.h                                                                        |
// | Description: Zstandard's format, which the console reads, without its compression: blocks that   |
// |              are stored as they are.                                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <string>
#include <string_view>

namespace updraft::legacy
{

// Zstandard's format, which the console reads, without its compression: blocks that are stored as they are.
class StoredZstd
{
public:
    static std::string of(std::string_view data);
};

} // namespace updraft::legacy
