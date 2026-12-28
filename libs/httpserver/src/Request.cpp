#include "updraft/httpserver/Request.h"

#include <boost/asio/ip/address.hpp>
#include <boost/beast/http/parser.hpp>
#include <boost/beast/http/string_body.hpp>
#include <cctype>

namespace updraft::http
{

std::string Request::header(const std::string& name) const
{
    const auto it = headers.find(name);

    return it == headers.end() ? std::string() : it->second;
}

} // namespace updraft::http
