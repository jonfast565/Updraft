#include "updraft/httpserver/ByteRange.h"

#include <boost/asio/ip/address.hpp>
#include <boost/beast/http/parser.hpp>
#include <boost/beast/http/string_body.hpp>
#include <algorithm>
#include <cctype>
#include <charconv>
#include <cstdint>
#include <cstddef>

namespace updraft::http
{

ByteRange::Kind ByteRange::parse(std::string_view header, std::uint64_t size, ByteRange* out)
{
    *out = { 0, size };
    constexpr std::string_view unit = "bytes=";

    if (!header.starts_with(unit))
    {
        return Kind::Whole;
    }

    header.remove_prefix(unit.size());

    const std::size_t dash = header.find('-');

    if (dash == 0 || dash == std::string_view::npos || header.find(',') != std::string_view::npos)
    {
        return Kind::Whole;
    }

    std::uint64_t first = 0;
    std::uint64_t last = 0;
    const auto part = header.substr(0, dash);
    const auto otherPart = header.substr(dash + 1);

    if (std::from_chars(part.data(), part.data() + part.size(), first).ptr != part.data() + part.size())
    {
        return Kind::Whole;
    }

    const bool open = otherPart.empty();

    if (!open && (std::from_chars(otherPart.data(), otherPart.data() + otherPart.size(), last).ptr !=
                      otherPart.data() + otherPart.size() ||
                  last < first))
    {
        return Kind::Whole;
    }

    if (first >= size)
    {
        return Kind::Unsatisfiable;
    }

    *out = { first, (open ? size - 1 : std::min(last, size - 1)) - first + 1 };

    return Kind::Part;
}

} // namespace updraft::http
