// +--------------------------------------------------------------------------------------------------+
// | File:        Uuid.h                                                                              |
// | Description: QUuid: a random (version 4) UUID.                                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <array>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <random>
#include <string>

namespace updraft::test
{

// QUuid: a random (version 4) UUID.
class Uuid
{
public:
    enum StringFormat
    {
        WithBraces = 0,
        WithoutBraces = 1,
        Id128 = 3
    };

    static Uuid createUuid()
    {
        std::random_device rd;
        Uuid u;

        for (auto& b : u.m_bytes)
        {
            b = std::uint8_t(rd());
        }

        u.m_bytes[6] = std::uint8_t((u.m_bytes[6] & 0x0F) | 0x40);
        u.m_bytes[8] = std::uint8_t((u.m_bytes[8] & 0x3F) | 0x80);
        return u;
    }

    std::string toString(int format = WithBraces) const
    {
        static const char hex[] = "0123456789abcdef";
        std::string out;

        for (std::size_t i = 0; i < m_bytes.size(); ++i)
        {
            if (format != Id128 && (i == 4 || i == 6 || i == 8 || i == 10))
            {
                out += '-';
            }

            out += hex[m_bytes[i] >> 4];
            out += hex[m_bytes[i] & 0xF];
        }

        return format == WithBraces ? "{" + out + "}" : out;
    }

private:
    std::array<std::uint8_t, 16> m_bytes{};
};

} // namespace updraft::test
