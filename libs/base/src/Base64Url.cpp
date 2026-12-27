#include "updraft/base/Base64Url.h"

#include "BitDigits.h"
#include "BitReader.h"

#include <cstdint>

namespace updraft::base
{

namespace
{

constexpr std::string_view kUrl = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";

}

std::string Base64Url::encode(std::string_view raw)
{
    return BitDigits::encodeBits(raw, 6, kUrl);
}

std::optional<std::string> Base64Url::decode(std::string_view text, std::size_t maxSize)
{
    if (text.size() > maxSize / 3 * 4 + 4)
    {
        return std::nullopt;
    }

    BitReader reader(6);

    for (const char c : text)
    {
        const std::size_t at = kUrl.find(c);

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

    std::string out = reader.take();

    if (out.size() > maxSize)
    {
        return std::nullopt;
    }

    return out;
}

} // namespace updraft::base
