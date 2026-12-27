#pragma once
#include "updraft/base/Time.h"

#include <optional>
#include <string>
#include <utility>
#include <variant>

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

// Minimal expected<T, Error> (C++20 has no std::expected).
template <typename T>
class Result
{
public:
    Result(T value)
        : m_v(std::move(value))
    {}

    Result(Error error)
        : m_v(std::move(error))
    {}

    bool ok() const { return std::holds_alternative<T>(m_v); }

    explicit operator bool() const { return ok(); }

    T& value() { return std::get<T>(m_v); }

    const T& value() const { return std::get<T>(m_v); }

    T* operator->() { return &value(); }

    const T* operator->() const { return &value(); }

    T& operator*() { return value(); }

    const T& operator*() const { return value(); }

    const Error& error() const { return std::get<Error>(m_v); }

private:
    std::variant<T, Error> m_v;
};

} // namespace updraft::base
