// +--------------------------------------------------------------------------------------------------+
// | File:        Error.h                                                                             |
// | Description: What went wrong in an operation: its kind, a message and, for web requests, the     |
// |              status and when to retry.                                                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Time.h"

#include <optional>
#include <string>

namespace updraft::base
{

struct Error
{
    enum class Kind
    {
        Network,     // transport failure, timeout, connection dropped
        Http,        // unexpected HTTP status
        NotFound,    // 404
        RateLimited, // API rate limit; see retryAfter
        Parse,       // malformed input
        TooLarge,    // input exceeded the caller's size cap
        Cancelled,
        HashMismatch,
        SizeMismatch,
        Io, // local disk error
        Signature,
    };
    Error() = default;

    Error(Kind k, std::string msg, int status = 0)
        : kind(k),
          message(std::move(msg)),
          httpStatus(status)
    {}

    Kind kind = Kind::Network;
    std::string message;
    int httpStatus = 0;
    std::optional<TimePoint> retryAfter; // RateLimited only
};

} // namespace updraft::base
