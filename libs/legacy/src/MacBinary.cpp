#include "updraft/legacy/MacBinary.h"

namespace updraft::legacy
{

namespace
{

std::uint32_t big(std::string_view s, std::size_t at, int bytes)
{
    std::uint32_t v = 0;

    for (int i = 0; i < bytes; ++i)
    {
        v = v << 8 | static_cast<unsigned char>(s[at + std::size_t(i)]);
    }

    return v;
}

std::int64_t padded(std::int64_t size)
{
    return (size + 127) / 128 * 128;
}

} // namespace

std::uint16_t MacBinary::crc(std::string_view bytes) // CRC-16/XMODEM
{
    std::uint16_t c = 0;

    for (const char ch : bytes)
    {
        c = std::uint16_t(c ^ static_cast<unsigned char>(ch) << 8);

        for (int bit = 0; bit < 8; ++bit)
        {
            c = std::uint16_t(c & 0x8000 ? c << 1 ^ 0x1021 : c << 1);
        }
    }

    return c;
}

std::optional<MacBinary> MacBinary::parse(std::string_view h, std::int64_t fileSize, std::string* why)
{
    const auto fail = [why](const char* m)
    {
        *why = m;
        return std::nullopt;
    };

    const bool shape = h.size() >= kHeader && h[0] == 0 && h[74] == 0 && h[82] == 0 && h[1] >= 1 && h[1] <= 63;
    if (!shape || crc(h.substr(0, 124)) != big(h, 124, 2))
    {
        return fail("Not a MacBinary file");
    }

    MacBinary m;
    m.type = big(h, 65, 4);
    m.creator = big(h, 69, 4);
    m.hasIcons = h[73] & 0x20;
    m.dataSize = big(h, 83, 4);
    m.resourceSize = big(h, 87, 4);
    const std::int64_t dataAt = std::int64_t(kHeader) + padded(big(h, 120, 2)),
                       resourceAt = dataAt + padded(m.dataSize);

    // the last part's padding may be missing
    if (dataAt + m.dataSize > fileSize || (m.resourceSize > 0 && resourceAt + m.resourceSize > fileSize) ||
        resourceAt > INT32_MAX)
    {
        return fail("The MacBinary file is cut off");
    }

    m.dataAt = std::uint32_t(dataAt);
    m.resourceAt = std::uint32_t(resourceAt);
    return m;
}

} // namespace updraft::legacy
