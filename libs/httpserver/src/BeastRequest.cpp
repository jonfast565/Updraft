#include "BeastRequest.h"

#include "updraft/base/Url.h"
#include "updraft/httpserver/Query.h"
#include "updraft/httpserver/Request.h"

#include <boost/asio/ip/address.hpp>
#include <boost/beast/http/parser.hpp>
#include <boost/beast/http/string_body.hpp>
#include <algorithm>
#include <cctype>
#include <cstdint>

namespace updraft::http
{

namespace
{

namespace beast = boost::beast;
namespace bhttp = boost::beast::http;

}

BeastRequest::State BeastRequest::parse(std::string_view bytes, std::size_t maxBody, Request* out, std::string* why,
                                        std::size_t* body)
{
    bhttp::request_parser<bhttp::string_body> p;

    p.eager(true);
    p.header_limit(std::uint32_t(std::min<std::size_t>(bytes.size() + 1, 1u << 20)));
    p.body_limit(maxBody);

    beast::error_code ec;
    std::size_t used = 0;
    while (!p.is_done())
    {
        const std::size_t n = p.put(boost::asio::buffer(bytes.data() + used, bytes.size() - used), ec);

        used += n;

        if (ec == bhttp::error::need_more && !p.is_header_done())
        {
            return State::Incomplete;
        }

        if (ec == bhttp::error::need_more)
        {
            ec = {};
        }

        if (ec == bhttp::error::body_limit)
        {
            return refuse(State::TooLarge, "request too large", why);
        }

        if (ec)
        {
            return refuse(State::Bad, ec.message(), why);
        }

        if (p.is_header_done() && p.get().count(bhttp::field::transfer_encoding))
        {
            return refuse(State::Bad, "Transfer-Encoding is not supported", why); // never guess the length
        }

        // Beast lets identical copies through (RFC 9110); two lengths are refused here whatever they say
        if (p.is_header_done() && p.get().count(bhttp::field::content_length) > 1)
        {
            return refuse(State::Bad, "more than one Content-Length", why);
        }

        if (body && p.is_header_done())
        {
            *body = std::size_t(p.content_length().value_or(0));
        }

        if (n == 0 && !p.is_done())
        {
            return State::Incomplete;
        }
    }

    return fill(p.release(), out, why);
}

BeastRequest::State BeastRequest::fill(bhttp::request<bhttp::string_body>&& m, Request* out, std::string* why)
{
    const std::string_view target = m.target();

    if (target.empty() || target.find_first_of(" \t") != std::string_view::npos)
    {
        return refuse(State::Bad, "bad request target", why);
    }

    Request request;
    request.method = std::string(m.method_string());
    const std::size_t found = target.find('?');
    request.path = base::Url::percentDecode(target.substr(0, found));

    if (found != std::string_view::npos)
    {
        request.query = Query::parse(target.substr(found + 1));
    }

    for (const auto& f : m)
    {
        std::string name(f.name_string());

        for (char& ch : name)
        {
            ch = char(std::tolower(static_cast<unsigned char>(ch)));
        }

        std::string& kept = request.headers[name];
        kept = name == "x-forwarded-for" && !kept.empty() ? kept + "," + std::string(f.value())
                                                          : std::string(f.value()); // one list, however it is spread
    }

    request.body = std::move(m.body());

    *out = std::move(request);

    return State::Complete;
}

} // namespace updraft::http
