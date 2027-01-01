#include "updraft/legacy/MacBinary.h"

namespace updraft::legacy
{

std::uint32_t MacBinary::big(std::string_view s, std::size_t at, int bytes)
{
    std::uint32_t v = 0;

    for (int i = 0; i < bytes; ++i)
    {
        v = v << 8 | static_cast<unsigned char>(s[at + std::size_t(i)]);
    }

    return v;
}

void MacBinary::put(std::string& s, std::size_t at, std::uint32_t value, int bytes)
{
    for (int i = bytes - 1; i >= 0; --i)
    {
        s[at + std::size_t(i)] = char(value & 0xff);
        value >>= 8;
    }
}

std::string MacBinary::header(std::string_view name, std::uint32_t created, std::uint32_t changed) const
{
    constexpr std::size_t kLongest = 63;
    constexpr std::uint32_t kVersion = 129; // MacBinary II
    constexpr std::uint32_t kHasIcons = 0x20;
    const std::string_view text = name.substr(0, kLongest);
    std::string out(kHeader, '\0');

    out[1] = char(text.size());

    out.replace(2, text.size(), text);
    put(out, 65, type, 4);
    put(out, 69, creator, 4);
    put(out, 73, hasIcons ? kHasIcons : 0, 1);
    put(out, 83, dataSize, 4);
    put(out, 87, resourceSize, 4);
    put(out, 91, created, 4);
    put(out, 95, changed, 4);
    put(out, 122, kVersion, 1);
    put(out, 123, kVersion, 1);
    put(out, 124, crc(std::string_view(out).substr(0, 124)), 2);
    return out;
}

std::int64_t MacBinary::padded(std::int64_t size)
{
    return (size + 127) / 128 * 128;
}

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

    MacBinary binary;
    binary.type = big(h, 65, 4);
    binary.creator = big(h, 69, 4);
    binary.hasIcons = h[73] & 0x20;
    binary.dataSize = big(h, 83, 4);
    binary.resourceSize = big(h, 87, 4);
    const std::int64_t dataAt = std::int64_t(kHeader) + padded(big(h, 120, 2));
    const std::int64_t resourceAt = dataAt + padded(binary.dataSize);

    // the last part's padding may be missing
    if (dataAt + binary.dataSize > fileSize ||
        (binary.resourceSize > 0 && resourceAt + binary.resourceSize > fileSize) || resourceAt > INT32_MAX)
    {
        return fail("The MacBinary file is cut off");
    }

    binary.dataAt = std::uint32_t(dataAt);
    binary.resourceAt = std::uint32_t(resourceAt);
    return binary;
}

} // namespace updraft::legacy
