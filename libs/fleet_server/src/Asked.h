// +--------------------------------------------------------------------------------------------------+
// | File:        Asked.h                                                                             |
// | Description: What a request about accounts says.                                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Caller.h"

#include "updraft/accounts/AccountAdmin.h"
#include "updraft/base/Json.h"
#include "updraft/httpserver/Request.h"

#include <cstddef>
#include <string>

// What a request about accounts says.
class Asked
{
public:
    using Json = updraft::base::Json;
    using Request = updraft::http::Request;

    static std::string bearer(const Request& r);                    // its token, "" without one
    static Json body(const Request& r);                             // an empty object when it is none
    static std::string part(const Request& r, std::size_t segment); // of the path, counted from 1
    static std::string client(const Json& body);                    // the program's name, "" when it can't be shown

    static updraft::accounts::AccountAdmin::By by(const Request& r, const Caller& c)
    {
        return { c.label(), r.client.address };
    }
};
