// +--------------------------------------------------------------------------------------------------+
// | File:        RequestParser.h                                                                     |
// | Description: The HTTP/1.1 request head and body from untrusted bytes, read by Boost.Beast's      |
// |              parser.                                                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/httpserver/Export.h"
#include "updraft/httpserver/Request.h"

#include <cstddef>
#include <string>
#include <string_view>

namespace updraft::http
{

// The HTTP/1.1 request head and body from untrusted bytes, read by Boost.Beast's parser. Everything is checked and a
// request is refused whole: a malformed request line or header, a missing HTTP version, line ends other than CRLF, a
// repeated or non-numeric Content-Length and any Transfer-Encoding are Bad (chunked bodies are not supported); a body
// over the limit is TooLarge. Bytes after a complete request are ignored.
class UPDRAFT_HTTPSERVER_EXPORT RequestParser
{
public:
    enum class State
    {
        Incomplete,
        Complete,
        Bad,
        TooLarge
    };
    static State parse(std::string_view bytes, std::size_t maxBody, Request* out, std::string* why = nullptr);
};

} // namespace updraft::http
