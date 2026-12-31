// +--------------------------------------------------------------------------------------------------+
// | File:        Replies.h                                                                           |
// | Description: What the classes that answer the console and the machines have in common.           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "OwnKey.h"

#include "updraft/base/Json.h"
#include "updraft/httpserver/HttpServer.h"
#include "updraft/httpserver/Request.h"

#include <cstdint>
#include <optional>
#include <string>

// What the classes that answer the console and the machines have in common.
class Replies
{
public:
    using Json = updraft::base::Json;
    using ResponderPtr = updraft::http::ResponderPtr;
    using Request = updraft::http::Request;

    static Json message(bool ok, const std::string& text);
    static bool send(const ResponderPtr& s, const OwnKey::Answer& answer); // always true: it has its answer
    static bool send(const ResponderPtr& s, const std::optional<OwnKey::Answer>& answer); // false: nothing was sent
    static bool isGet(const ResponderPtr& s, const Request& r); // false: refused, and answered
    // ?after=, 0 without one; nullopt: refused, and answered
    static std::optional<std::int64_t> after(const ResponderPtr& s, const Request& r);
};
