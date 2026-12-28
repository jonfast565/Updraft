#include "updraft/httpserver/Peer.h"

#include "updraft/base/Text.h"

#include <boost/asio/ip/address.hpp>
#include <boost/beast/http/parser.hpp>
#include <boost/beast/http/string_body.hpp>
#include <algorithm>
#include <cctype>

namespace updraft::http
{

Peer Peer::v4(const unsigned char (&b)[4])
{
    std::string text = std::to_string(b[0]);

    for (int i = 1; i < 4; ++i)
    {
        text += "." + std::to_string(b[i]);
    }

    return { text, text, b[0] == 127, text };
}

Peer Peer::v6(const unsigned char (&b)[16])
{
    static constexpr unsigned char mapped[12] = { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xff, 0xff };
    static constexpr unsigned char one[16] = { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1 };

    if (std::equal(mapped, mapped + 12, b))
    {
        return v4({ b[12], b[13], b[14], b[15] });
    }

    static const char digits[] = "0123456789abcdef";
    std::string text;

    for (int i = 0; i < 16; ++i)
    {
        if (i > 0 && i % 2 == 0)
        {
            text += ':';
        }

        text += digits[b[i] >> 4];
        text += digits[b[i] & 15];
    }

    return { text, text.substr(0, 19) + "::/64", std::equal(one, one + 16, b), text.substr(0, 14) + "::/48" };
}

std::optional<Peer> Peer::of(const std::string& address)
{
    std::string text(base::Text::trimmed(address));

    const auto colon = text.find(':');
    if (text.starts_with('['))
    {
        text = text.substr(1, text.find(']') == std::string::npos ? std::string::npos : text.find(']') - 1);
    }
    else if (colon != std::string::npos && text.find(':', colon + 1) == std::string::npos)
    {
        text.resize(colon);
    }

    boost::system::error_code ec;
    const auto result = boost::asio::ip::make_address(text, ec);

    if (ec)
    {
        return std::nullopt;
    }

    if (result.is_v4())
    {
        unsigned char b[4];

        std::ranges::copy(result.to_v4().to_bytes(), b);
        return v4(b);
    }

    unsigned char b[16];

    std::ranges::copy(result.to_v6().to_bytes(), b);
    return v6(b);
}

} // namespace updraft::http
