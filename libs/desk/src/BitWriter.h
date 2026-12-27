// +--------------------------------------------------------------------------------------------------+
// | File:        BitWriter.h                                                                         |
// | Description: Writes a stream bit by bit, the way H.264 (7.2, 9.1) does.                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/desk/Export.h"

#include <cstddef>
#include <cstdint>
#include <string>

namespace updraft::desk
{

// Writes a stream bit by bit, the way H.264 (7.2, 9.1) does.
class UPDRAFT_DESK_EXPORT BitWriter
{
public:
    void bits(std::uint32_t value, int count);

    void flag(bool on) { bits(on, 1); }

    void ue(std::uint32_t value); // Exp-Golomb

    void se(int value) { ue(value > 0 ? std::uint32_t(value) * 2 - 1 : std::uint32_t(-value) * 2); }

    void stop(); // the 1 that ends a unit, and zeros up to a whole byte

    void align()
    {
        while (m_bits % 8)
        {
            flag(false);
        }
    }

    std::size_t count() const { return m_bits; }

    const std::string& bytes() const { return m_bytes; }

private:
    std::string m_bytes;
    std::size_t m_bits = 0;
};

} // namespace updraft::desk
