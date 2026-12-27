// +--------------------------------------------------------------------------------------------------+
// | File:        BeastRequest.h                                                                      |
// | Description: One request through Beast's parser, turned into a Request (lower-case header names; |
// |              the last of a repeated header wins).                                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/httpserver/Request.h"
#include "updraft/httpserver/RequestParser.h"

#include <boost/asio/ip/address.hpp>
#include <boost/beast/http/parser.hpp>
#include <boost/beast/http/string_body.hpp>
#include <cctype>

namespace updraft::http
{

namespace beast = boost::beast;
namespace bhttp = boost::beast::http;

// One request through Beast's parser, turned into a Request (lower-case header names; the last of a repeated header
// wins). The parser does the HTTP grammar and the Content-Length rules; the rules of this server are added here.
class BeastRequest
{
public:
    using State = RequestParser::State;

    // *body: how long the body is, once the head is there.
    static State parse(std::string_view bytes, std::size_t maxBody, Request* out, std::string* why,
                       std::size_t* body = nullptr);

private:
    static State refuse(State s, std::string reason, std::string* why)
    {
        if (why)
        {
            *why = std::move(reason);
        }

        return s;
    }

    static State fill(bhttp::request<bhttp::string_body>&& m, Request* out, std::string* why);
};

} // namespace updraft::http
