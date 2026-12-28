#include "updraft/httpserver/Query.h"

#include "updraft/base/Url.h"

#include <boost/asio/ip/address.hpp>
#include <boost/beast/http/parser.hpp>
#include <boost/beast/http/string_body.hpp>
#include <algorithm>
#include <cctype>
#include <cstddef>

namespace updraft::http
{

Query Query::parse(std::string_view raw)
{
    Query query;
    query.m_raw = raw;

    std::size_t start = 0;
    while (start <= raw.size())
    {
        const std::size_t end = std::min(raw.find('&', start), raw.size());

        const std::string_view item = raw.substr(start, end - start);
        if (!item.empty())
        {
            const std::size_t eq = item.find('=');

            query.m_items.emplace_back(base::Url::percentDecode(item.substr(0, eq)),
                                       eq == std::string_view::npos ? std::string()
                                                                    : base::Url::percentDecode(item.substr(eq + 1)));
        }

        start = end + 1;
    }

    return query;
}

std::string Query::value(std::string_view name) const
{
    for (const auto& [k, v] : m_items)
    {
        if (k == name)
        {
            return v;
        }
    }

    return {};
}

bool Query::has(std::string_view name) const
{
    for (const auto& item : m_items)
    {
        if (item.first == name)
        {
            return true;
        }
    }

    return false;
}

} // namespace updraft::http
