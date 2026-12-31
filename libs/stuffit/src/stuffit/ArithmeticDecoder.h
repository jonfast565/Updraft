// +--------------------------------------------------------------------------------------------------+
// | File:        ArithmeticDecoder.h                                                                 |
// | Description: Decodes the arithmetic coding of StuffIt's method 15.                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Model.h"
#include "PackedFork.h"

#include <new>

namespace updraft::legacy::stuffit
{

class ArithmeticDecoder
{
public:
    explicit ArithmeticDecoder(PackedFork& in)
        : m_in(in)
    {
        for (int i = 0; i < kBits; ++i)
        {
            m_code = m_code << 1 | in.highBit();
        }
    }

    bool ok() const { return m_in.ok(); }

    int symbol(Model& m);

    std::uint32_t bits(Model& m, int count); // the first one is the lowest

private:
    static constexpr int kBits = 26;
    static constexpr std::uint32_t kHalf = 1u << (kBits - 2);
    PackedFork& m_in;
    std::uint32_t m_range = kHalf << 1;
    std::uint32_t m_code = 0;
};

} // namespace updraft::legacy::stuffit
