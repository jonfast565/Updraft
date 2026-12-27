#include "updraft/httpserver/RequestParser.h"

#include "BeastRequest.h"
#include "updraft/httpserver/Request.h"

#include <boost/asio/ip/address.hpp>
#include <boost/beast/http/parser.hpp>
#include <boost/beast/http/string_body.hpp>
#include <cctype>

namespace updraft::http
{

RequestParser::State RequestParser::parse(std::string_view bytes, std::size_t maxBody, Request* out, std::string* why)
{
    return BeastRequest::parse(bytes, maxBody, out, why);
}

} // namespace updraft::http
