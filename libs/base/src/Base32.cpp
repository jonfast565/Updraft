#include "updraft/base/Base32.h"

#include "BitDigits.h"
#include "BitReader.h"

#include <cstddef>
#include <cstdint>

namespace updraft::base
{

namespace
{

constexpr std::string_view k32 = "ABCDEFGHIJKLMNOPQRSTUVWXYZ234567";

}

std::string Base32::encode(std::string_view raw)
{
    return BitDigits::encodeBits(raw, 5, k32);
}

std::optional<std::string> Base32::decode(std::string_view text)
{
    BitReader reader(5);

    for (char c : text)
    {
        if (c == ' ' || c == '-')
        {
            continue;
        }

        if (c >= 'a' && c <= 'z')
        {
            c = char(c - 'a' + 'A');
        }

        const std::size_t at = k32.find(c);

        if (at == std::string_view::npos)
        {
            return std::nullopt;
        }

        reader.add(std::uint32_t(at));
    }

    if (!reader.clean())
    {
        return std::nullopt;
    }

    return reader.take();
}

} // namespace updraft::base
