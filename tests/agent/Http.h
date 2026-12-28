// +--------------------------------------------------------------------------------------------------+
// | File:        Http.h                                                                              |
// | Description: One request of a test to a server with a token, and the status and JSON it          |
// |              answered.                                                                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "support/Fetch.h"
#include "support/JsonOps.h"
#include "support/Url.h"

#include <string>

using namespace updraft;

struct Http
{
    static Http request(const std::string& method, const ::updraft::test::Url& url, const std::string& token,
                        const std::string& body = {})
    {
        const auto result = updraft::test::Fetch::run(method == "POST" ? "POST" : "GET", url.toString(), token, body);

        return { result.status, ::updraft::test::JsonOps::parse(result.body) };
    }

    int status = 0;
    ::updraft::base::Json body;
};
