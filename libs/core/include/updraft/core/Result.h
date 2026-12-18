#pragma once
#include "updraft/core/Export.h"
#include <QDateTime>
#include <QString>
#include <optional>
#include <utility>
#include <variant>

namespace updraft {

struct UPDRAFT_CORE_EXPORT Error {
    enum class Kind {
        Network,      // transport failure, timeout, connection dropped
        Http,         // unexpected HTTP status
        NotFound,     // 404
        RateLimited,  // GitHub API rate limit; see retryAfter
        Parse,        // malformed response body
        TooLarge,     // response exceeded the caller's size cap
        Cancelled,
        HashMismatch,
        SizeMismatch,
        Io,           // local disk error
        Signature,
    };
    Error() = default;
    Error(Kind k, QString msg, int status = 0) : kind(k), message(std::move(msg)), httpStatus(status) {}

    Kind kind = Kind::Network;
    QString message;
    int httpStatus = 0;
    QDateTime retryAfter; // RateLimited only

    QString toString() const { return message; }
};

// Minimal expected<T, Error> (C++20 has no std::expected).
template <typename T>
class Result {
public:
    Result(T value) : m_v(std::move(value)) {}
    Result(Error error) : m_v(std::move(error)) {}

    bool ok() const { return std::holds_alternative<T>(m_v); }
    explicit operator bool() const { return ok(); }
    T &value() { return std::get<T>(m_v); }
    const T &value() const { return std::get<T>(m_v); }
    T *operator->() { return &value(); }
    const T *operator->() const { return &value(); }
    T &operator*() { return value(); }
    const T &operator*() const { return value(); }
    const Error &error() const { return std::get<Error>(m_v); }

private:
    std::variant<T, Error> m_v;
};

} // namespace updraft
