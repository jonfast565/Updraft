// +--------------------------------------------------------------------------------------------------+
// | File:        BitDigits.h                                                                         |
// | Description: Writes bytes as digits of a given alphabet, for encodings such as Base32 and        |
// |              Base64.                                                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <string>
#include <string_view>

namespace updraft::base
{

class BitDigits
{
public:
    // Bytes regrouped into `bits`-wide digits of `alphabet`, the last one padded with zero bits.
    static std::string encodeBits(std::string_view raw, int bits, std::string_view alphabet);
};

} // namespace updraft::base
