// +--------------------------------------------------------------------------------------------------+
// | File:        FetchResult.h                                                                       |
// | Description: The whole of one HTTP exchange, as co_await Fetch gives it.                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Error.h"
#include "updraft/io/Export.h"
#include "updraft/io/HttpResponse.h"

#include <optional>

namespace updraft::io
{

// The whole of one HTTP exchange, as co_await Fetch gives it.
struct UPDRAFT_IO_EXPORT FetchResult
{
    HttpResponse response;
    std::string body;
    std::optional<base::Error> error; // transport failure or a body over the cap; an HTTP status is not an error

    bool ok() const { return !error; }
};

} // namespace updraft::io
