// +--------------------------------------------------------------------------------------------------+
// | File:        Writer.h                                                                            |
// | Description: Positions are 0 to 1 of a display, scrolling is in lines.                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/sealed/ByteWriter.h"

#include <algorithm>
#include <cmath>

namespace updraft::desk
{

// Positions are 0 to 1 of a display, scrolling is in lines.
class Writer : public sealed::ByteWriter
{
public:
    using ByteWriter::ByteWriter;

    static std::uint32_t part(double v) { return std::uint32_t(std::clamp(v, 0.0, 1.0) * 4294967295.0 + 0.5); }

    // Small numbers in few bytes, either way from zero.
    Writer& small(int v);

    static std::uint32_t lines(double v)
    {
        return std::uint32_t(std::int32_t(std::floor(std::clamp(v, -1000.0, 1000.0) * 256 + 0.5)));
    }
};

} // namespace updraft::desk
