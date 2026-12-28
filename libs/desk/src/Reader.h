// +--------------------------------------------------------------------------------------------------+
// | File:        Reader.h                                                                            |
// | Description: Reads the bytes of a screen sharing message, with bounds on small numbers and       |
// |              scroll distances.                                                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/sealed/ByteReader.h"

#include <cmath>

namespace updraft::desk
{

class Reader : public sealed::ByteReader
{
public:
    using ByteReader::ByteReader;

    int small();

    double part() { return num<std::uint32_t>() / 4294967295.0; }

    double lines()
    {
        const auto result = std::int32_t(num<std::uint32_t>());

        check(result >= -256000 && result <= 256000);
        return result / 256.0;
    }
};

} // namespace updraft::desk
