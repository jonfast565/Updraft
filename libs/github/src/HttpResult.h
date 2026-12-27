// +--------------------------------------------------------------------------------------------------+
// | File:        HttpResult.h                                                                        |
// | Description: The status, headers and body of one answer from GitHub.                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/io/HttpHeader.h"

#include <string>
#include <string_view>
#include <vector>

namespace updraft
{

struct HttpResult
{
    int status = 0;
    std::string body;
    std::vector<io::HttpHeader> headers;
    std::string header(std::string_view name) const; // case-insensitive; "" if absent
};

} // namespace updraft
