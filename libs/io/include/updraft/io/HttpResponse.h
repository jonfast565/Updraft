// +--------------------------------------------------------------------------------------------------+
// | File:        HttpResponse.h                                                                      |
// | Description: The status, final address and headers of an HTTP answer.                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/io/Export.h"
#include "updraft/io/HttpHeader.h"

#include <string>
#include <string_view>
#include <vector>

namespace updraft::io
{

struct UPDRAFT_IO_EXPORT HttpResponse
{
    int status = 0;  // HTTP status; file URLs map to 200 / 403 / 404
    std::string url; // the URL this response came from
    std::vector<HttpHeader> headers;

    std::string header(std::string_view name) const; // case-insensitive; "" if absent
};

} // namespace updraft::io
