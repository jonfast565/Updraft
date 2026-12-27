// +--------------------------------------------------------------------------------------------------+
// | File:        BitReader.h                                                                         |
// | Description: Adds one digit; false once bits are left over that no encoder writes.               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <cstdint>
#include <string>

namespace updraft::base
{

// Adds one digit; false once bits are left over that no encoder writes.
class BitReader
{
public:
    explicit BitReader(int bits)
        : m_bits(bits)
    {}

    void add(std::uint32_t digit);

    bool clean() const { return m_have < m_bits && m_acc == 0; }

    std::string take() { return std::move(m_out); }

private:
    int m_bits;
    int m_have = 0;
    std::uint32_t m_acc = 0;
    std::string m_out;
};

} // namespace updraft::base
