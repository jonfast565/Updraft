// +--------------------------------------------------------------------------------------------------+
// | File:        TarFormat.h                                                                         |
// | Description: Sums a tar header's checksum.                                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <cstdint>
#include <cstring>

namespace updraft::pkg
{

class TarFormat
{
    using quint64 = std::uint64_t;

public:
    static constexpr int kBlock = 512;
    static quint64 sumHeader(const char* h);
};

} // namespace updraft::pkg
