#include "updraft/httpserver/TrustedProxies.h"

#include "updraft/base/Text.h"
#include "updraft/httpserver/Peer.h"

#include <boost/asio/ip/address.hpp>
#include <boost/beast/http/parser.hpp>
#include <boost/beast/http/string_body.hpp>
#include <cctype>
#include <cstdint>
#include <cstddef>
#include <algorithm>

namespace updraft::http
{

std::vector<unsigned char> TrustedProxies::bytesOf(const Peer& p)
{
    boost::system::error_code ec;
    const auto otherResult = boost::asio::ip::make_address(p.address, ec);

    if (ec)
    {
        return {};
    }

    if (otherResult.is_v4())
    {
        const auto result = otherResult.to_v4().to_bytes();

        return { result.begin(), result.end() };
    }

    const auto result = otherResult.to_v6().to_bytes();

    return { result.begin(), result.end() };
}

std::optional<TrustedProxies> TrustedProxies::parse(const std::vector<std::string>& names, std::string* why)
{
    TrustedProxies out;

    for (const std::string& name : names)
    {
        const auto slash = name.find('/');

        const auto p = name.find('[') == std::string::npos ? Peer::of(name.substr(0, slash)) : std::nullopt;
        Range range
        {
            p ? bytesOf(*p) : std::vector<unsigned char>{},
            0
        };

        range.bits = int(range.bytes.size()) * 8;

        std::int64_t bits = range.bits;

        if (range.bytes.empty() ||
            (slash != std::string::npos &&
             (!base::Text::toInt64(name.substr(slash + 1), &bits) || bits < 1 || bits > range.bits)))
        {
            *why = "'" + name + "' is no address or network, such as 10.0.0.5 or 10.1.0.0/16";

            return std::nullopt;
        }

        range.bits = int(bits);
        out.m_ranges.push_back(std::move(range));
    }

    return out;
}

bool TrustedProxies::contains(const Peer& p) const
{
    if (m_ranges.empty())
    {
        return false;
    }

    const auto bytes = bytesOf(p);

    const auto matches = [&](const Range& r)
    {
        if (r.bytes.size() != bytes.size())
        {
            return false;
        }

        for (int i = 0; i < r.bits; ++i)
        {
            if (((r.bytes[std::size_t(i / 8)] ^ bytes[std::size_t(i / 8)]) >> (7 - i % 8)) & 1)
            {
                return false;
            }
        }

        return true;
    };

    return std::ranges::any_of(m_ranges, matches);
}

Peer TrustedProxies::client(const Peer& peer, const std::string& forwardedFor) const
{
    Peer at = peer;

    auto names = base::Text::split(forwardedFor, ',');
    while (!names.empty() && contains(at))
    {
        const auto before = Peer::of(names.back());

        if (!before)
        {
            return at;
        }

        at = *before;
        names.pop_back();
    }

    return at;
}

} // namespace updraft::http
